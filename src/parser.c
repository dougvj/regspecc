#include "parser.h"
#include <assert.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <yaml.h>

#define INDENT "  "
#define STRVAL(x) ((x) ? (char *)(x) : "")

void indent(int level) {
  int i;
  for (i = 0; i < level; i++) {
    fprintf(stderr, "%s", INDENT);
  }
}

static char *strdup(const char *s) {
  char *d = malloc(strlen(s) + 1);
  if (d) {
    strcpy(d, s);
  }
  return d;
}

static const char *EVENT_TYPE_STR_MAP[] = {
    [YAML_NO_EVENT] = "no-event",
    [YAML_STREAM_START_EVENT] = "stream-start-event",
    [YAML_STREAM_END_EVENT] = "stream-end-event",
    [YAML_DOCUMENT_START_EVENT] = "document-start-event",
    [YAML_DOCUMENT_END_EVENT] = "document-end-event",
    [YAML_ALIAS_EVENT] = "alias-event",
    [YAML_SCALAR_EVENT] = "scalar-event",
    [YAML_SEQUENCE_START_EVENT] = "sequence-start-event",
    [YAML_SEQUENCE_END_EVENT] = "sequence-end-event",
    [YAML_MAPPING_START_EVENT] = "mapping-start-event",
    [YAML_MAPPING_END_EVENT] = "mapping-end-event",
};

const char *event_type_str(yaml_event_type_t type) {
  assert(type >= 0 && type < sizeof(EVENT_TYPE_STR_MAP) / sizeof(char *));
  return EVENT_TYPE_STR_MAP[type];
}

void print_event(yaml_event_t *event, const char *fmt, ...) {
  static int level = 0;

  switch (event->type) {
  case YAML_NO_EVENT:
  case YAML_ALIAS_EVENT:
    indent(level);
    fprintf(stderr, "no-event (%d)", event->type);
    goto print_msg;
  case YAML_MAPPING_START_EVENT:
  case YAML_STREAM_START_EVENT:
  case YAML_DOCUMENT_START_EVENT:
  case YAML_SEQUENCE_START_EVENT:
    indent(level++);
    goto print;
  case YAML_MAPPING_END_EVENT:
  case YAML_STREAM_END_EVENT:
  case YAML_DOCUMENT_END_EVENT:
  case YAML_SEQUENCE_END_EVENT:
    indent(--level);
    goto print;
  case YAML_SCALAR_EVENT:
    indent(level);
    fprintf(stderr, "%s (%d) = {value=\"%s\", length=%d}",
            event_type_str(event->type), event->type,
            STRVAL(event->data.scalar.value), (int)event->data.scalar.length);
    goto print_msg;
  }
  if (level < 0) {
    fprintf(stderr, "indentation underflow!\n");
    level = 0;
  }
  return;
print:
  fprintf(stderr, "%s (%d)", event_type_str(event->type), event->type);
  va_list args;
print_msg:
  va_start(args, fmt);
  fprintf(stderr, ": ");
  vfprintf(stderr, fmt, args);
  fprintf(stderr, "\n");
  va_end(args);
}

void report_issue(yaml_event_t *event, const char *msg, ...) {
  va_list(args);
  va_start(args, msg);
  fprintf(stderr, "Error at line %lu: ", event->start_mark.line);
  vfprintf(stderr, msg, args);
  fprintf(stderr, "\n");
  va_end(args);
}

void report_unexpected_event(yaml_event_t *event, yaml_event_type_t expected,
                             char *point_of_failure) {
  report_issue(event, "Expected %s event while %s, got %s",
               event_type_str(expected), point_of_failure,
               event_type_str(event->type));
}

void report_parser_problem(yaml_parser_t *parser) {
  fprintf(stderr, "YAML Parser error at line %lu: %s",
          parser->problem_mark.line, parser->problem);
}

#define MAX_KEY_LEN 1024

// Append a new zero-initialized reg_type to a spec and return a pointer
// to it. Invalidates any previously-returned pointer into spec->reg_types
// — the caller must not cache such pointers across the call.
static struct reg_type *append_reg_type(struct reg_spec *spec) {
  spec->num_reg_types++;
  spec->reg_types =
      realloc(spec->reg_types, spec->num_reg_types * sizeof(struct reg_type));
  struct reg_type *t = &spec->reg_types[spec->num_reg_types - 1];
  memset(t, 0, sizeof(*t));
  t->bit_width = BIT_OFFSET_INVALID;
  return t;
}

// Lazily allocate the reg_type backing a reg that uses inline layout
// (fields, bit_width, or register-level named_values). Returns the
// existing one if already created for this reg. Uses the same append
// path as named types — anonymous vs named differ only in when `name`
// gets set.
static struct reg_type *ensure_reg_type(struct reg_spec *spec,
                                        struct reg_type **cur) {
  if (*cur == NULL) {
    *cur = append_reg_type(spec);
  }
  return *cur;
}

// Resolve each reg's type_name to a pointer into spec->reg_types. Runs
// once after parse completes and no more reallocs will occur, so the
// pointers stay valid. Returns false if any reg references a type_name
// that does not exist.
static bool resolve_reg_types(struct reg_spec *spec) {
  bool ok = true;
  for (int i = 0; i < spec->num_regs; i++) {
    struct reg *r = &spec->regs[i];
    if (r->type_name == NULL) {
      fprintf(stderr,
              "Register '%s' has no resolvable type (no inline layout and "
              "no `type:` reference)\n",
              r->name ? r->name : "(unnamed)");
      ok = false;
      continue;
    }
    r->type = NULL;
    for (int j = 0; j < spec->num_reg_types; j++) {
      struct reg_type *t = &spec->reg_types[j];
      if (t->name && strcmp(t->name, r->type_name) == 0) {
        r->type = t;
        break;
      }
    }
    if (r->type == NULL) {
      fprintf(stderr,
              "Register '%s' references unknown reg_type '%s'\n",
              r->name ? r->name : "(unnamed)", r->type_name);
      ok = false;
    }
  }
  return ok;
}

struct reg_spec *parse_yaml(const char *filename, int *num_reg_specs) {
  FILE *input = fopen(filename, "r");
  if (!input) {
    fprintf(stderr, "Could not open file %s\n", filename);
    return NULL;
  }
  yaml_parser_t parser;
  yaml_parser_initialize(&parser);
  yaml_parser_set_input_file(&parser, input);
  enum parse_states {
    STATE_START,
    STATE_REGSPEC_LIST,
    STATE_REGSPEC,
    STATE_REGSPEC_MAP,
    STATE_REGSPEC_MAP_STR_VAL,
    STATE_REG_LIST,
    STATE_REG,
    STATE_REG_MAP,
    STATE_REG_MAP_STR_VAL,
    STATE_NAMED_VALUE_LIST,
    STATE_NAMED_VALUE,
    STATE_NAMED_VALUE_MAP,
    STATE_NAMED_VALUE_MAP_STR_VAL,
    STATE_FIELD_LIST,
    STATE_FIELD,
    STATE_FIELD_MAP,
    STATE_FIELD_MAP_STR_VAL,
    STATE_REG_TYPE,
    STATE_REG_TYPE_LIST,
    STATE_REG_TYPE_MAP,
    STATE_REG_TYPE_MAP_STR_VAL,
  } state = STATE_START;
  enum parse_states end_named_value_state = STATE_START;
  static __attribute((unused)) const char *STATE_STR_MAP[] = {
      [STATE_START] = "start",
      [STATE_REGSPEC_LIST] = "regspec-list",
      [STATE_REGSPEC] = "regspec",
      [STATE_REGSPEC_MAP] = "regspec-map",
      [STATE_REGSPEC_MAP_STR_VAL] = "regspec-map-str-val",
      [STATE_REG_LIST] = "reg-list",
      [STATE_REG] = "reg",
      [STATE_REG_MAP] = "reg-map",
      [STATE_REG_MAP_STR_VAL] = "reg-map-str-val",
      [STATE_FIELD_LIST] = "field-list",
      [STATE_FIELD] = "field",
      [STATE_FIELD_MAP] = "field-map",
      [STATE_FIELD_MAP_STR_VAL] = "field-map-str-val",
      [STATE_NAMED_VALUE_LIST] = "named-value-list",
      [STATE_NAMED_VALUE] = "named-value",
      [STATE_NAMED_VALUE_MAP] = "named-value-map",
      [STATE_NAMED_VALUE_MAP_STR_VAL] = "named-value-map-str-val",
      [STATE_REG_TYPE] = "reg-type",
      [STATE_REG_TYPE_LIST] = "reg-type-list",
      [STATE_REG_TYPE_MAP] = "reg-type-map",
      [STATE_REG_TYPE_MAP_STR_VAL] = "reg-type-map-str-val",
  };
  yaml_event_t event;
  char cur_key[MAX_KEY_LEN] = {0};
  struct reg_spec *spec = NULL;
  struct reg_spec *cur_spec = NULL;
  int num_specs = 0;
  struct reg *cur_reg = NULL;
  // cur_reg_type is where field/named_values parsing deposits data.
  // Anonymous (inline fields on a reg) and named (top-level reg_types)
  // are allocated and filled through the same append_reg_type path — the
  // only difference is where/when the name is set. Pointer is valid
  // within the scope of one reg or one named reg_type entry; the next
  // append invalidates earlier pointers, so don't cache across scopes.
  struct reg_type *cur_reg_type = NULL;
  struct field *cur_field = NULL;
  struct named_value *cur_named_value = NULL;
  struct named_values_list *cur_named_values_list = NULL;
  // end_field_state selects the map state to return to when the field list
  // closes — either STATE_REG_MAP (inline fields on a reg) or
  // STATE_REG_TYPE_MAP (fields on a named reg_type).
  enum parse_states end_field_state = STATE_START;
  do {
    if (!yaml_parser_parse(&parser, &event)) {
      report_parser_problem(&parser);
      return NULL;
    }
    // print_event(&event, "state=%s(%d)", STATE_STR_MAP[state], state);
    switch (state) {
    case STATE_START:
      switch (event.type) {
      case YAML_STREAM_START_EVENT:
        state = STATE_START;
        break;
      case YAML_DOCUMENT_START_EVENT:
        state = STATE_REGSPEC_LIST;
        break;
      case YAML_STREAM_END_EVENT:
        state = STATE_START;
        break;
      default:
        report_unexpected_event(&event, YAML_STREAM_START_EVENT,
                                "parsing stream");
        return NULL;
      }
      break;
    case STATE_REGSPEC_LIST:
      switch (event.type) {
      case YAML_SEQUENCE_START_EVENT:
        state = STATE_REGSPEC;
        break;
      case YAML_DOCUMENT_END_EVENT:
        state = STATE_START;
        break;
      default:
        report_unexpected_event(&event, YAML_SEQUENCE_START_EVENT,
                                "parsing regspec list");
        return NULL;
      }
      break;
    case STATE_REGSPEC:
      switch (event.type) {
      case YAML_MAPPING_START_EVENT:
        state = STATE_REGSPEC_MAP;
        num_specs++;
        printf("num_specs=%d\n", num_specs);
        spec = realloc(spec, num_specs * sizeof(struct reg_spec));
        memset(&spec[num_specs - 1], 0, sizeof(struct reg_spec));
        cur_spec = &spec[num_specs - 1];
        break;
      case YAML_SEQUENCE_END_EVENT:
        state = STATE_REGSPEC_LIST;
        break;
      default:
        report_unexpected_event(&event, YAML_MAPPING_START_EVENT,
                                "parsing regspec mapping");
        return NULL;
      }
      break;
    case STATE_REGSPEC_MAP:
      switch (event.type) {
      case YAML_MAPPING_END_EVENT:
        state = STATE_REGSPEC;
        break;
      case YAML_SCALAR_EVENT:
        strncpy(cur_key, (char *)event.data.scalar.value, MAX_KEY_LEN);
        if (strcmp(cur_key, "regs") == 0) {
          state = STATE_REG;
        } else if (strcmp(cur_key, "reg_types") == 0) {
          state = STATE_REG_TYPE;
        } else {
          state = STATE_REGSPEC_MAP_STR_VAL;
        }
        break;
      default:
        report_unexpected_event(&event, YAML_MAPPING_END_EVENT,
                                "parsing regspec mapping key");
        return NULL;
      }
      break;
    case STATE_REGSPEC_MAP_STR_VAL:
      if (event.type == YAML_SCALAR_EVENT) {
        if (strcmp(cur_key, "name") == 0) {
          cur_spec->name = strdup((char *)event.data.scalar.value);
        } else if (strcmp(cur_key, "description") == 0) {
          cur_spec->description = strdup((char *)event.data.scalar.value);
        } else {
          report_issue(&event, "Unexpected key in spec '%s'\n", cur_key);
          return NULL;
        }
        cur_key[0] = '\0';
        state = STATE_REGSPEC_MAP;
      } else {
        report_unexpected_event(&event, YAML_SCALAR_EVENT,
                                "parsing regspec string value");
        return NULL;
      }
      break;
    case STATE_REG:
      switch (event.type) {
      case YAML_SEQUENCE_START_EVENT:
        state = STATE_REG_LIST;
        break;
      default:
        report_unexpected_event(&event, YAML_SEQUENCE_START_EVENT,
                                "parsing reg value");
        return NULL;
      }
      break;
    case STATE_REG_LIST:
      switch (event.type) {
      case YAML_SEQUENCE_END_EVENT:
        // Back to the regspec map so the next key (regs or reg_types or
        // the regspec MAPPING_END) can be routed. Earlier versions of
        // this parser bounced through STATE_REG, which only accepted
        // MAPPING_END — that required `regs:` to be the last key.
        state = STATE_REGSPEC_MAP;
        break;
      case YAML_MAPPING_START_EVENT:
        state = STATE_REG_MAP;
        cur_spec->num_regs++;
        cur_spec->regs =
            realloc(cur_spec->regs, cur_spec->num_regs * sizeof(struct reg));
        cur_reg = &cur_spec->regs[cur_spec->num_regs - 1];
        memset(cur_reg, 0, sizeof(struct reg));
        cur_reg->byte_offset = BYTE_OFFSET_INVALID;
        cur_reg->access = REG_ACCESS_RW;
        cur_reg_type = NULL;
        break;
      default:
        report_unexpected_event(&event, YAML_MAPPING_START_EVENT,
                                "parsing reg list");
        return NULL;
      }
      break;
    case STATE_REG_MAP:
      switch (event.type) {
      case YAML_MAPPING_END_EVENT:
        // End of reg: if this reg accumulated inline layout data (an
        // anonymous reg_type was allocated), finalize its name from the
        // reg name and record the reference so the resolver picks it up.
        // If cur_reg->name is NULL the validator will complain; don't
        // strdup(NULL) here.
        if (cur_reg_type != NULL && cur_reg_type->name == NULL &&
            cur_reg->name != NULL) {
          cur_reg_type->name = strdup(cur_reg->name);
          cur_reg->type_name = strdup(cur_reg->name);
        }
        cur_reg_type = NULL;
        state = STATE_REG_LIST;
        break;
      case YAML_SCALAR_EVENT:
        strncpy(cur_key, (char *)event.data.scalar.value, MAX_KEY_LEN);
        if (strcmp(cur_key, "fields") == 0) {
          ensure_reg_type(cur_spec, &cur_reg_type);
          end_field_state = STATE_REG_MAP;
          state = STATE_FIELD;
        } else {
          state = STATE_REG_MAP_STR_VAL;
        }
        break;
      default:
        report_unexpected_event(&event, YAML_MAPPING_END_EVENT,
                                "parsing reg map");
        return NULL;
      }
      break;
    case STATE_REG_MAP_STR_VAL:
      switch (event.type) {
      case YAML_SCALAR_EVENT:
        if (strcmp(cur_key, "name") == 0) {
          cur_reg->name = strdup((char *)event.data.scalar.value);
        } else if (strcmp(cur_key, "description") == 0) {
          cur_reg->description = strdup((char *)event.data.scalar.value);
        } else if (strcmp(cur_key, "byte_offset") == 0) {
          cur_reg->byte_offset =
              strtoul((char *)event.data.scalar.value, NULL, 0);
        } else if (strcmp(cur_key, "bit_width") == 0) {
          ensure_reg_type(cur_spec, &cur_reg_type)->bit_width =
              strtoul((char *)event.data.scalar.value, NULL, 0);
        } else if (strcmp(cur_key, "access") == 0) {
          if (strcmp((char *)event.data.scalar.value, "r") == 0) {
            cur_reg->access = REG_ACCESS_R;
          } else if (strcmp((char *)event.data.scalar.value, "w") == 0) {
            cur_reg->access = REG_ACCESS_W;
          } else if (strcmp((char *)event.data.scalar.value, "rw") == 0) {
            cur_reg->access = REG_ACCESS_RW;
          } else {
            report_issue(&event, "Invalid register access '%s'",
                         (char *)event.data.scalar.value);
            return NULL;
          }
        } else if (strcmp(cur_key, "type") == 0) {
          cur_reg->type_name = strdup((char *)event.data.scalar.value);
        } else {
          report_issue(&event, "Unexpected key in register '%s'", cur_key);
          return NULL;
        }
        cur_key[0] = '\0';
        state = STATE_REG_MAP;
        break;
      case YAML_SEQUENCE_START_EVENT:
        if (strcmp(cur_key, "named_values") == 0) {
          state = STATE_NAMED_VALUE;
          end_named_value_state = STATE_REG_MAP;
          cur_named_values_list =
              &ensure_reg_type(cur_spec, &cur_reg_type)->named_values_list;
        } else {
          report_issue(&event, "Unexpected key in field spec '%s'", cur_key);
          return NULL;
        }
        break;
      default:
        report_unexpected_event(&event, YAML_SCALAR_EVENT,
                                "parsing register string value");
        return NULL;
      }
      break;
    case STATE_FIELD:
      if (event.type == YAML_SEQUENCE_START_EVENT) {
        state = STATE_FIELD_LIST;
      } else {
        report_unexpected_event(&event, YAML_SEQUENCE_START_EVENT,
                                "parsing field value");
        return NULL;
      }
      break;
    case STATE_FIELD_LIST:
      switch (event.type) {
      case YAML_SEQUENCE_END_EVENT:
        state = end_field_state;
        break;
      case YAML_MAPPING_START_EVENT:
        state = STATE_FIELD_MAP;
        cur_reg_type->num_fields++;
        cur_reg_type->fields = realloc(
            cur_reg_type->fields,
            cur_reg_type->num_fields * sizeof(struct field));
        cur_field = &cur_reg_type->fields[cur_reg_type->num_fields - 1];
        memset(cur_field, 0, sizeof(struct field));
        cur_field->bit_offset = BIT_OFFSET_INVALID;
        cur_field->bit_width = BIT_OFFSET_INVALID;
        break;
      default:
        report_unexpected_event(&event, YAML_MAPPING_START_EVENT,
                                "parsing field list");
        return NULL;
      }
      break;
    case STATE_FIELD_MAP:
      switch (event.type) {
      case YAML_MAPPING_END_EVENT:
        state = STATE_FIELD_LIST;
        break;
      case YAML_SCALAR_EVENT:
        strncpy(cur_key, (char *)event.data.scalar.value, MAX_KEY_LEN);
        state = STATE_FIELD_MAP_STR_VAL;
        break;
      default:
        report_unexpected_event(&event, YAML_SCALAR_EVENT, "parsing field map");
        return NULL;
      }
      break;
    case STATE_FIELD_MAP_STR_VAL:
      switch (event.type) {
      case YAML_SCALAR_EVENT:
        if (strcmp(cur_key, "name") == 0) {
          cur_field->name = strdup((char *)event.data.scalar.value);
        } else if (strcmp(cur_key, "description") == 0) {
          cur_field->description = strdup((char *)event.data.scalar.value);
        } else if (strcmp(cur_key, "bit_offset") == 0) {
          cur_field->bit_offset =
              strtoul((char *)event.data.scalar.value, NULL, 0);
        } else if (strcmp(cur_key, "bit_width") == 0) {
          cur_field->bit_width =
              strtoul((char *)event.data.scalar.value, NULL, 0);
        } else {
          report_issue(&event, "Unexpected key in field spec '%s'", cur_key);
          return NULL;
        }
        cur_key[0] = '\0';
        state = STATE_FIELD_MAP;
        break;
      case YAML_SEQUENCE_START_EVENT:
        if (strcmp(cur_key, "named_values") == 0) {
          state = STATE_NAMED_VALUE;
          end_named_value_state = STATE_FIELD_MAP;
          cur_named_values_list = &cur_field->named_values_list;
        } else {
          report_issue(&event, "Unexpected key in field spec '%s'", cur_key);
          return NULL;
        }
        break;
      default:
        report_unexpected_event(&event, YAML_SCALAR_EVENT,
                                "parsing field string value");
        return NULL;
      }
      break;
    case STATE_NAMED_VALUE:
      switch (event.type) {
      case YAML_SEQUENCE_END_EVENT:
        state = end_named_value_state;
        break;
      case YAML_MAPPING_START_EVENT:
        state = STATE_NAMED_VALUE_MAP;
        cur_named_values_list->num_named_values++;
        cur_named_values_list->named_values =
            realloc(cur_named_values_list->named_values,
                    cur_named_values_list->num_named_values *
                        sizeof(struct named_value));
        cur_named_value =
            &cur_named_values_list
                 ->named_values[cur_named_values_list->num_named_values - 1];
        memset(cur_named_value, 0, sizeof(struct named_value));
        break;
      default:
        report_unexpected_event(&event, YAML_MAPPING_START_EVENT,
                                "parsing field named value list");
        return NULL;
      }
      break;
    case STATE_NAMED_VALUE_LIST:
      switch (event.type) {
      case YAML_SEQUENCE_END_EVENT:
        state = STATE_FIELD_MAP;
        break;
      case YAML_MAPPING_START_EVENT:
        state = STATE_NAMED_VALUE;
        break;
      default:
        report_unexpected_event(&event, YAML_MAPPING_START_EVENT,
                                "parsing field named value list");
        return NULL;
      }
      break;
    case STATE_NAMED_VALUE_MAP:
      switch (event.type) {
      case YAML_MAPPING_END_EVENT:
        state = STATE_NAMED_VALUE;
        break;
      case YAML_SCALAR_EVENT:
        strncpy(cur_key, (char *)event.data.scalar.value, MAX_KEY_LEN);
        state = STATE_NAMED_VALUE_MAP_STR_VAL;
        break;
      default:
        report_unexpected_event(&event, YAML_SCALAR_EVENT,
                                "parsing field named value map");
        return NULL;
      }
      break;
    case STATE_NAMED_VALUE_MAP_STR_VAL:
      switch (event.type) {
      case YAML_SCALAR_EVENT:
        if (strcmp(cur_key, "name") == 0) {
          cur_named_value->name = strdup((char *)event.data.scalar.value);
        } else if (strcmp(cur_key, "value") == 0) {
          cur_named_value->value =
              strtoul((char *)event.data.scalar.value, NULL, 0);
        } else if (strcmp(cur_key, "description") == 0) {
          cur_named_value->description =
              strdup((char *)event.data.scalar.value);
        } else {
          report_issue(&event, "Unexpected key in field named value '%s'",
                       cur_key);
          return NULL;
        }
        cur_key[0] = '\0';
        state = STATE_NAMED_VALUE_MAP;
        break;
      default:
        report_unexpected_event(&event, YAML_SCALAR_EVENT,
                                "parsing field named value string value");
        return NULL;
      }
      break;
    case STATE_REG_TYPE:
      switch (event.type) {
      case YAML_SEQUENCE_START_EVENT:
        state = STATE_REG_TYPE_LIST;
        break;
      default:
        report_unexpected_event(&event, YAML_SEQUENCE_START_EVENT,
                                "parsing reg_types value");
        return NULL;
      }
      break;
    case STATE_REG_TYPE_LIST:
      switch (event.type) {
      case YAML_SEQUENCE_END_EVENT:
        cur_reg_type = NULL;
        state = STATE_REGSPEC_MAP;
        break;
      case YAML_MAPPING_START_EVENT:
        state = STATE_REG_TYPE_MAP;
        cur_reg_type = append_reg_type(cur_spec);
        break;
      default:
        report_unexpected_event(&event, YAML_MAPPING_START_EVENT,
                                "parsing reg_types list");
        return NULL;
      }
      break;
    case STATE_REG_TYPE_MAP:
      switch (event.type) {
      case YAML_MAPPING_END_EVENT:
        state = STATE_REG_TYPE_LIST;
        break;
      case YAML_SCALAR_EVENT:
        strncpy(cur_key, (char *)event.data.scalar.value, MAX_KEY_LEN);
        if (strcmp(cur_key, "fields") == 0) {
          end_field_state = STATE_REG_TYPE_MAP;
          state = STATE_FIELD;
        } else {
          state = STATE_REG_TYPE_MAP_STR_VAL;
        }
        break;
      default:
        report_unexpected_event(&event, YAML_MAPPING_END_EVENT,
                                "parsing reg_type map");
        return NULL;
      }
      break;
    case STATE_REG_TYPE_MAP_STR_VAL:
      switch (event.type) {
      case YAML_SCALAR_EVENT:
        if (strcmp(cur_key, "name") == 0) {
          cur_reg_type->name = strdup((char *)event.data.scalar.value);
        } else if (strcmp(cur_key, "description") == 0) {
          cur_reg_type->description = strdup((char *)event.data.scalar.value);
        } else if (strcmp(cur_key, "bit_width") == 0) {
          cur_reg_type->bit_width =
              strtoul((char *)event.data.scalar.value, NULL, 0);
        } else {
          report_issue(&event, "Unexpected key in reg_type '%s'", cur_key);
          return NULL;
        }
        cur_key[0] = '\0';
        state = STATE_REG_TYPE_MAP;
        break;
      case YAML_SEQUENCE_START_EVENT:
        if (strcmp(cur_key, "named_values") == 0) {
          state = STATE_NAMED_VALUE;
          end_named_value_state = STATE_REG_TYPE_MAP;
          cur_named_values_list = &cur_reg_type->named_values_list;
        } else {
          report_issue(&event, "Unexpected key in reg_type '%s'", cur_key);
          return NULL;
        }
        break;
      default:
        report_unexpected_event(&event, YAML_SCALAR_EVENT,
                                "parsing reg_type string value");
        return NULL;
      }
      break;
    }

  } while (event.type != YAML_STREAM_END_EVENT);
  yaml_parser_delete(&parser);
  fclose(input);
  for (int i = 0; i < num_specs; i++) {
    if (!resolve_reg_types(&spec[i])) {
      fprintf(stderr, "Failed to resolve register types for spec '%s'\n",
              spec[i].name);
      return NULL;
    }
  }
  *num_reg_specs = num_specs;
  return spec;
}
