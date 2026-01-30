#ifndef __PARSER_H_
#define __PARSER_H_
#include "reg_spec.h"

struct reg_spec* parse_yaml(const char *filename, int* num_reg_specs);

#endif
