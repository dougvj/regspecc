#include "validator.h"
#include <stdio.h>
#include <string.h>

static bool validate_reg_type(struct reg_type *type, const char *spec_name,
                              FILE *output, int *error_count) {
  bool ok = true;
  if (type->name == NULL) {
    fprintf(output, "Reg_type in spec '%s' has no name\n", spec_name);
    (*error_count)++;
    ok = false;
  }
  if (type->bit_width == BIT_OFFSET_INVALID) {
    fprintf(output, "Reg_type '%s' has no explicit bit_width\n",
            type->name ? type->name : "(unnamed)");
    (*error_count)++;
    ok = false;
  }
  if (type->named_values_list.num_named_values > 0 && type->num_fields > 0) {
    fprintf(output,
            "Reg_type '%s' has both register-level named values and "
            "fields; only one is permitted\n",
            type->name ? type->name : "(unnamed)");
    (*error_count)++;
    ok = false;
  }
  for (int j = 0; j < type->named_values_list.num_named_values; j++) {
    struct named_value *nv = &type->named_values_list.named_values[j];
    if (nv->name == NULL) {
      fprintf(output, "Named value %d of reg_type '%s' has no name\n", j,
              type->name ? type->name : "(unnamed)");
      (*error_count)++;
      ok = false;
    }
    if (nv->value >= (max_field_size_t)(1 << type->bit_width)) {
      fprintf(output, "Named value '%s' of reg_type '%s' is out of range\n",
              nv->name, type->name ? type->name : "(unnamed)");
      (*error_count)++;
      ok = false;
    }
  }
  for (int j = 0; j < type->num_fields; j++) {
    struct field *field1 = &type->fields[j];
    if (field1->name == NULL) {
      fprintf(output, "Field %d of reg_type '%s' has no name\n", j,
              type->name ? type->name : "(unnamed)");
      (*error_count)++;
      ok = false;
    }
    if (field1->bit_width == BIT_OFFSET_INVALID) {
      fprintf(output, "Field '%s' has no explicit bit_width\n", field1->name);
      (*error_count)++;
      ok = false;
    }
    if (field1->bit_offset == BIT_OFFSET_INVALID) {
      fprintf(output, "Field '%s' has no explicit bit_offset\n", field1->name);
      (*error_count)++;
      ok = false;
    }
    for (int k = 0; k < field1->named_values_list.num_named_values; k++) {
      struct named_value *nv = &field1->named_values_list.named_values[k];
      if (nv->name == NULL) {
        fprintf(output,
                "Named value %d of field '%s' of reg_type '%s' has no name\n",
                k, field1->name, type->name ? type->name : "(unnamed)");
        (*error_count)++;
        ok = false;
      }
      if (nv->value >= (max_field_size_t)(1 << field1->bit_width)) {
        fprintf(output,
                "Named value '%s' of field '%s' of reg_type '%s' is out of "
                "range\n",
                nv->name, field1->name,
                type->name ? type->name : "(unnamed)");
        (*error_count)++;
        ok = false;
      }
    }
    long field1_start = field1->bit_offset;
    long field1_end = field1->bit_offset + field1->bit_width;
    if (field1_end > type->bit_width) {
      fprintf(output,
              "Field '%s' (offset %d, width %d) exceeds reg_type '%s' "
              "(size %d)\n",
              field1->name, field1->bit_offset, field1->bit_width,
              type->name ? type->name : "(unnamed)", type->bit_width);
      (*error_count)++;
      ok = false;
    }
    for (int k = j + 1; k < type->num_fields; k++) {
      struct field *field2 = &type->fields[k];
      long field2_start = field2->bit_offset;
      long field2_end = field2->bit_offset + field2->bit_width;
      if (field1_start < field2_end && field1_end > field2_start) {
        fprintf(output,
                "Field '%s' (offset %d, width %d) overlaps with field "
                "'%s' (offset %d, width %d) of reg_type '%s'\n",
                field1->name, field1->bit_offset, field1->bit_width,
                field2->name, field2->bit_offset, field2->bit_width,
                type->name ? type->name : "(unnamed)");
        (*error_count)++;
        ok = false;
      }
    }
  }
  return ok;
}

bool validate_reg_spec(struct reg_spec *reg_spec, FILE *output) {
  int error_count = 0;
  // Reg_type names must be unique within a spec so the resolver can look
  // them up deterministically and the generator does not emit duplicate
  // enum definitions.
  for (int i = 0; i < reg_spec->num_reg_types; i++) {
    struct reg_type *ti = &reg_spec->reg_types[i];
    if (ti->name == NULL) continue;
    for (int j = i + 1; j < reg_spec->num_reg_types; j++) {
      struct reg_type *tj = &reg_spec->reg_types[j];
      if (tj->name && strcmp(ti->name, tj->name) == 0) {
        fprintf(output,
                "Duplicate reg_type name '%s' in spec '%s' (a named type "
                "and an inline reg layout likely share the same name)\n",
                ti->name, reg_spec->name);
        error_count++;
      }
    }
  }
  for (int i = 0; i < reg_spec->num_reg_types; i++) {
    validate_reg_type(&reg_spec->reg_types[i], reg_spec->name, output,
                      &error_count);
  }
  for (int i = 0; i < reg_spec->num_regs; i++) {
    struct reg *reg1 = &reg_spec->regs[i];
    if (reg1->name == NULL) {
      fprintf(output, "Register %d has no name\n", i);
      error_count++;
    }
    if (reg1->byte_offset == BYTE_OFFSET_INVALID) {
      fprintf(output, "Register '%s' has no explicit byte_offset\n",
              reg1->name);
      error_count++;
    }
    if (reg1->type == NULL) {
      fprintf(output,
              "Register '%s' has no resolved reg_type (parser/resolver bug "
              "or undefined `type:` reference)\n",
              reg1->name);
      error_count++;
      continue;
    }
    for (int j = i + 1; j < reg_spec->num_regs; j++) {
      struct reg *reg2 = &reg_spec->regs[j];
      if (reg2->type == NULL) continue;
      long reg1_start = reg1->byte_offset;
      long reg1_end = reg1->byte_offset + reg1->type->bit_width / 8;
      long reg2_start = reg2->byte_offset;
      long reg2_end = reg2->byte_offset + reg2->type->bit_width / 8;
      if (reg1_start < reg2_end && reg1_end > reg2_start) {
        // Overlap is only an error if both regs have the same access
        // direction (read is 1, write is 2, rw is 3 — bitwise AND detects
        // a shared direction).
        if (reg1->access & reg2->access) {
          fprintf(output,
                  "Register '%s' (offset %d) overlaps with register '%s' "
                  "(offset %d) of the same read/write type\n",
                  reg1->name, reg1->byte_offset, reg2->name,
                  reg2->byte_offset);
          error_count++;
        }
      }
    }
  }
  if (error_count > 0) {
    fprintf(output, "Found %d errors in register specification '%s'\n",
            error_count, reg_spec->name);
    return false;
  }
  return true;
}
