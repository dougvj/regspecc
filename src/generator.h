#ifndef __GENERATOR_H_
#define __GENERATOR_H_
#include "reg_spec.h"
#include <stdbool.h>

bool generate_header(struct reg_spec *specs, int num_reg_specs,
                     const char *filename);

#endif
