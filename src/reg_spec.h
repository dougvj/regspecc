#ifndef __REGSPEC_H_
#define __REGSPEC_H_
#include <stdint.h>

enum reg_width {
  REG_SIZE_8 = 8,
  REG_SIZE_16 = 16,
  REG_SIZE_32 = 32,
  REG_SIZE_64 = 64,
};

enum reg_type {
  REG_TYPE_RW = 3,
  REG_TYPE_R = 1,
  REG_TYPE_W = 2,
};

#define BYTE_OFFSET_INVALID 0xFFFFFFFF
#define BIT_OFFSET_INVALID 0xFF

#if __SIZEOF_POINTER__ == 8
typedef uint64_t max_field_size_t;
#define MAX_BITFIELD_SIZE 64
#elif __SIZEOF_POINTER__ == 4
typedef uint32_t max_field_size_t;
#define MAX_BITFIELD_SIZE 32
#elif __SIZEOF_POINTER__ == 2
#warning "16 bit pointers! Report this to the author"
typedef uint16_t max_field_size_t;
#define MAX_BITFIELD_SIZE 16
#endif

// This is a named value for a field. For example, a field may be called
//
struct named_value {
  // The name of the field
  const char *name;
  // Operational description
  const char *description;
  // Value of the field
  max_field_size_t value;
};

struct named_values_list {
  int num_named_values;
  struct named_value *named_values;
};

struct field {
  // The name of the field
  const char *name;
  // Operational description
  const char *description;
  // Offset of the field in the register, for example, 0 would be the LSB
  uint8_t bit_offset;
  // Width of the field. 1 is one bit, 3 is 3 bits etc.
  uint8_t bit_width;
  // Default reset value of the field
  max_field_size_t reset_value;
  struct named_values_list named_values_list;
};

struct reg {
  // Name of the register
  const char *name;
  // Operational description
  const char *description;
  // The size of the register
  enum reg_width bit_width;
  // THe number of fields described in the register, may be 0
  int num_fields;
  // fields array
  struct field *fields;
  // Offset of the register in the register map
  uint32_t byte_offset;
  // Type of the register
  enum reg_type type;
  // Default reset value of the register. Only applies to parts of the register
  // that are not covered by fields
  max_field_size_t reset_value;
  struct named_values_list named_values_list;
};

struct reg_spec {
  // Name of the register map
  const char *name;
  // description of the register map
  const char *description;
  // Number of described register
  int num_regs;
  // List of registers
  struct reg *regs;
  // Registers organized by their offset?
  struct reg *regs_map;
};

#endif
