#ifndef __VALIDATOR_H_
#define __VALIDATOR_H_
#include "reg_spec.h"
#include <stdio.h>
#include <stdbool.h>

bool validate_reg_spec(struct reg_spec* reg_spec, FILE* output);

#endif
