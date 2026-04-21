#include "generator.h"
#include <stdio.h>
#include <string.h>

static void create_identifier(char *identifier, const char *name,
                              int max_length) {
  int i = 0;
  int j = 0;
  for (; i < max_length && name[i] != '\0'; i++) {
    if (name[i] >= 'a' && name[i] <= 'z') {
      identifier[j] = name[i] - 'a' + 'A';
    } else if (name[i] >= 'A' && name[i] <= 'Z') {
      identifier[j] = name[i];
    } else if (name[i] >= '0' && name[i] <= '9') {
      identifier[j] = name[i];
    } else {
      if (j != 0 && identifier[j - 1] != '_') {
        identifier[j] = '_';
      } else {
        continue;
      }
    }
    j++;
  }
  identifier[j] = '\0';
}

static void to_lower(char *str) {
  for (int i = 0; str[i] != '\0'; i++) {
    if (str[i] >= 'A' && str[i] <= 'Z') {
      str[i] = str[i] - 'A' + 'a';
    }
  }
}

static void to_upper(char *str) {
  for (int i = 0; str[i] != '\0'; i++) {
    if (str[i] >= 'a' && str[i] <= 'z') {
      str[i] = str[i] - 'a' + 'A';
    }
  }
}

static max_field_size_t gen_mask(int bit_width, int bit_offset) {
  max_field_size_t mask = 0;
  for (int i = 0; i < bit_width; i++) {
    mask |= (1 << i);
  }
  mask <<= bit_offset;
  return mask;
}

#define MAX_IDENTIFIER_NAME 256

void generate_named_values_list(FILE *fp, const char *named_values_set_name,
                                struct named_values_list *list) {
  fprintf(fp, "enum %s_values {\n", named_values_set_name);
  for (int i = 0; i < list->num_named_values; i++) {
    struct named_value *named_value = &list->named_values[i];
    char named_value_name[MAX_IDENTIFIER_NAME];
    create_identifier(named_value_name, named_value->name,
                      sizeof(named_value_name));
    char named_values_set_name_upper[MAX_IDENTIFIER_NAME];
    strcpy(named_values_set_name_upper, named_values_set_name);
    to_upper(named_values_set_name_upper);
    fprintf(fp, "  %s_%s = 0x%08lx, /* %s */\n", named_values_set_name_upper,
            named_value_name, named_value->value,
            named_value->description);
  }
  fprintf(fp, "};\n");
  fprintf(fp, "\n");
}

// Emit the mask/offset/value enums for a single reg_type. Named types
// (shared across multiple regs) and anonymous types (backing one reg's
// inline fields) flow through the exact same code path — the parser
// gives anonymous types the reg's name, so the emitted enum prefix is
// identical for both cases.
static void generate_reg_type(FILE *fp, const char *spec_name,
                              const char *spec_name_lower,
                              struct reg_type *type) {
  char type_name[MAX_IDENTIFIER_NAME];
  char type_name_lower[MAX_IDENTIFIER_NAME];
  create_identifier(type_name, type->name, sizeof(type_name));
  strcpy(type_name_lower, type_name);
  to_lower(type_name_lower);
  if (type->num_fields == 0) {
    if (type->named_values_list.num_named_values > 0) {
      char named_values_set_name[MAX_IDENTIFIER_NAME * 4];
      snprintf(named_values_set_name, sizeof(named_values_set_name), "%s_%s",
               spec_name_lower, type_name_lower);
      generate_named_values_list(fp, named_values_set_name,
                                 &type->named_values_list);
    }
    return;
  }
  fprintf(fp, "/* %s (masks) */\n", type->name);
  fprintf(fp, "enum %s_%s_fields {\n", spec_name_lower, type_name_lower);
  for (int j = 0; j < type->num_fields; j++) {
    struct field *field = &type->fields[j];
    char field_name[MAX_IDENTIFIER_NAME];
    create_identifier(field_name, field->name, sizeof(field_name));
    max_field_size_t mask = gen_mask(field->bit_width, field->bit_offset);
    fprintf(fp, "  %s_%s_%s = 0x%08lx, /* %s */\n", spec_name, type_name,
            field_name, mask, field->description);
  }
  fprintf(fp, "};\n");
  fprintf(fp, "\n");
  fprintf(fp, "/* %s (offsets) */\n", type->name);
  fprintf(fp, "enum %s_%s_offsets {\n", spec_name_lower, type_name_lower);
  for (int j = 0; j < type->num_fields; j++) {
    struct field *field = &type->fields[j];
    char field_name[MAX_IDENTIFIER_NAME];
    create_identifier(field_name, field->name, sizeof(field_name));
    fprintf(fp, "  %s_%s_%s_OFFSET = %d, /* %s */\n", spec_name, type_name,
            field_name, field->bit_offset, field->description);
  }
  fprintf(fp, "};\n");
  fprintf(fp, "\n");
  for (int j = 0; j < type->num_fields; j++) {
    struct field *field = &type->fields[j];
    if (field->named_values_list.num_named_values > 0) {
      char field_name[MAX_IDENTIFIER_NAME];
      create_identifier(field_name, field->name, sizeof(field_name));
      char field_name_lower[MAX_IDENTIFIER_NAME];
      strcpy(field_name_lower, field_name);
      to_lower(field_name_lower);
      char named_values_set_name[MAX_IDENTIFIER_NAME * 4];
      snprintf(named_values_set_name, sizeof(named_values_set_name), "%s_%s_%s",
               spec_name_lower, type_name_lower, field_name_lower);
      generate_named_values_list(fp, named_values_set_name,
                                 &field->named_values_list);
    }
  }
}

bool generate_header(struct reg_spec *specs, int num_reg_specs,
                     const char *output_file) {
  if (num_reg_specs == 0) {
    fprintf(stderr, "No register specs to generate\n");
    return true;
  }
  FILE *fp = fopen(output_file, "w");
  if (fp == NULL) {
    fprintf(stderr, "Failed to open file %s\n", output_file);
    return false;
  }
  char header_guard[MAX_IDENTIFIER_NAME];
  create_identifier(header_guard, output_file, sizeof(header_guard));
  fprintf(fp, "// This file is generated by regspec compiler. Do not edit.\n");
  fprintf(fp, "#ifndef _%s_\n", header_guard);
  fprintf(fp, "#define _%s_\n", header_guard);
  fprintf(fp, "\n");
  for (int i = 0; i < num_reg_specs; i++) {
    fprintf(stderr, "Generating %s\n", specs[i].name);
    if (specs[i].num_regs == 0) {
      fprintf(stderr, "No registers in %s\n", specs[i].name);
      continue;
    }
    struct reg_spec *spec = &specs[i];
    char spec_name[MAX_IDENTIFIER_NAME];
    char spec_name_lower[MAX_IDENTIFIER_NAME];
    create_identifier(spec_name, spec->name, sizeof(spec_name));
    // Create a lower case version of the spec name
    strcpy(spec_name_lower, spec_name);
    to_lower(spec_name_lower);
    fprintf(fp, "enum %s_regs {\n", spec_name_lower);
    for (int i = 0; i < spec->num_regs; i++) {
      struct reg *reg = &spec->regs[i];
      char reg_name[MAX_IDENTIFIER_NAME];
      create_identifier(reg_name, reg->name, sizeof(reg_name));
      fprintf(fp, "  %s_%s = 0x%08x /* %s */,\n", spec_name, reg_name,
              reg->byte_offset, reg->description);
    }
    fprintf(fp, "};\n");
    fprintf(fp, "\n");
    // Emit one set of mask/offset/value enums per reg_type. Anonymous
    // types (from inline fields on a reg) and named types (shared across
    // multiple regs) flow through the same code — anonymous ones just
    // happen to have a name equal to their reg's name.
    for (int j = 0; j < spec->num_reg_types; j++) {
      generate_reg_type(fp, spec_name, spec_name_lower, &spec->reg_types[j]);
    }
  }
  fprintf(fp, "#endif\n");
  // Generate useful expression macros
  fprintf(fp, "#ifndef __REGSPEC_MACROS__\n");
  fprintf(fp, "#define __REGSPEC_MACROS__\n");
  fprintf(fp, "#define REG_FIELD(field, value) \\\n");
  fprintf(fp, "  (((value) << (field ## _OFFSET)) & (field))\n");
  fprintf(fp, "#define REG_SET_FIELD(reg, field, value) \\\n");
  fprintf(fp, "  (reg) = (((reg) & ~(field)) | (REG_FIELD(field, value)))\n");
  fprintf(fp, "\n");

  fprintf(fp, "#define REG_GET_FIELD(reg, field) \\\n");
  fprintf(fp, "  (((reg) & (field)) >> (field ## _OFFSET))\n");
  fprintf(fp, "#endif\n");
  return true;
}
