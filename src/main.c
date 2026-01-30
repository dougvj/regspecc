#include <stdio.h>
#include <stdlib.h>
#include "parser.h"
#include "generator.h"
#include "validator.h"

int main(int argc, char **argv) {
  if (argc != 3) {
    fprintf(stderr, "Usage: %s <input yaml file> <output C header file>", argv[0]);
    return 1;
  }
  const char *input_file = argv[1];
  const char *output_file = argv[2];
  int num_reg_specs = 0;
  struct reg_spec* spec = parse_yaml(input_file, &num_reg_specs);
  if (spec == NULL) {
    fprintf(stderr, "Failed to parse yaml file %s\n", input_file);
    return 1;
  }
  // Validate each one
  for (int i = 0; i < num_reg_specs; i++) {
    if(!validate_reg_spec(&spec[i], stderr)) {
      fprintf(stderr, "Failed to validate register spec %s\n", spec[i].name);
      return 1;
    }
  }
  if (!generate_header(spec, num_reg_specs, output_file)) {
    fprintf(stderr, "Failed to generate header file %s\n", output_file);
    return 1;
  }
  return 0;
}
