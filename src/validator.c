#include "validator.h"
#include <stdio.h>

bool validate_reg_spec(struct reg_spec *reg_spec, FILE *output) {
  int error_count = 0;
  // Check that no registers overlap
  for (int i = 0; i < reg_spec->num_regs; i++) {
    struct reg *reg1 = &reg_spec->regs[i];
    if (reg1->name == NULL) {
      fprintf(output, "Register %d has no name\n", i);
      error_count++;
    }
    if (reg1->bit_width == BIT_OFFSET_INVALID) {
      fprintf(output, "Register '%s' has no explicit bit_width\n", reg1->name);
      error_count++;
    }
    if (reg1->byte_offset == BYTE_OFFSET_INVALID) {
      fprintf(output, "Register '%s' has no explicit byte_offset\n", reg1->name);
      error_count++;
    }
    if (reg1->named_values_list.num_named_values > 0 && reg1->num_fields > 0) {
      fprintf(output, "Register '%s' has named values and fields, should only have one\n", reg1->name);
      error_count++;
    }
    for (int j = 0; j < reg1->named_values_list.num_named_values; j++) {
      struct named_value *named_value = &reg1->named_values_list.named_values[j];
      if (named_value->name == NULL) {
        fprintf(output, "Named value %d of register '%s' has no name\n", j, reg1->name);
        error_count++;
      }
      // If the value is not in the range of the register, it is an Error
      if (named_value->value >= (max_field_size_t)(1 << reg1->bit_width)) {
        fprintf(output, "Named value '%s' of register '%s' is out of range\n", named_value->name, reg1->name);
        error_count++;
      }
    }
    for (int j = i + 1; j < reg_spec->num_regs; j++) {
      struct reg *reg2 = &reg_spec->regs[j];
      long reg1_start = reg1->byte_offset;
      long reg1_end = reg1->byte_offset + reg1->bit_width / 8;
      long reg2_start = reg2->byte_offset;
      long reg2_end = reg2->byte_offset + reg2->bit_width / 8;
      if (reg1_start < reg2_end && reg1_end > reg2_start) {
        // We have an overlap, but it may be because one is read
        // and the other is write. Check for that using btiwise AND
        // because read is 1, write is 2, and read/write is 3.
        if (reg1->type & reg2->type) {
          fprintf(output, "Register '%s' (offset %d) overlaps with register '%s' "
                          "(offset %d) of the same read/write type\n",
                  reg1->name, reg1->byte_offset, reg2->name, reg2->byte_offset);
          error_count++;
        }
      }
    }
    // Check all fields do not overlap or exceed register size
    for (int j = 0; j < reg1->num_fields; j++) {
      struct field *field1 = &reg1->fields[j];
      if (field1->name == NULL) {
        fprintf(output, "Field %d of register '%s' has no name\n", j, reg1->name);
        error_count++;
      }
      if (field1->bit_width == BIT_OFFSET_INVALID) {
        fprintf(output, "Field '%s' has no explicit bit_width\n", field1->name);
        error_count++;
      }
      if (field1->bit_offset == BIT_OFFSET_INVALID) {
        fprintf(output, "Field '%s' has no explicit bit_offset\n", field1->name);
        error_count++;
      }
      // Check the named values
      for (int k = 0; k < field1->named_values_list.num_named_values; k++) {
        struct named_value *named_value = &field1->named_values_list.named_values[k];
        if (named_value->name == NULL) {
          fprintf(output, "Named value %d of field '%s' of register '%s' has no name\n",
                  k, field1->name, reg1->name);
          error_count++;
        }
        // If the value is not in the range of the field, it is an Error
        if (named_value->value >= (max_field_size_t)(1 << field1->bit_width)) {
          fprintf(output, "Named value '%s' of field '%s' of register '%s' is out of range\n",
                  named_value->name, field1->name, reg1->name);
          error_count++;
        }
      }
      long field1_start = field1->bit_offset;
      long field1_end = field1->bit_offset + field1->bit_width;
      if (field1_end > reg1->bit_width) {
        fprintf(output, "Field '%s' (offset %d, width %d) exceeds register '%s' "
                        "(offset %d, size %d)\n",
                field1->name, field1->bit_offset, field1->bit_width, reg1->name,
                reg1->byte_offset, reg1->bit_width);
        error_count++;
      }
      for (int k = j + 1; k < reg1->num_fields; k++) {
        struct field *field2 = &reg1->fields[k];
        long field2_start = field2->bit_offset;
        long field2_end = field2->bit_offset + field2->bit_width;
        if (field1_start < field2_end && field1_end > field2_start) {
          fprintf(output, "Field '%s' (offset %d, width %d) overlaps with field "
                          "'%s' (offset %d, width %d) of register '%s' (offset %d)\n",
                  field1->name, field1->bit_offset, field1->bit_width,
                  field2->name, field2->bit_offset, field2->bit_width,
                  reg1->name, reg1->byte_offset);
          error_count++;
        }
      }
    }
  }
  if(error_count > 0) {
    fprintf(output, "Found %d errors in register specification '%s'\n", error_count, reg_spec->name);
    return false;
  }
  return true;
}
