#pragma once

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

typedef unsigned int uint;
typedef struct i2c_inst { unsigned unused; } i2c_inst_t;
extern i2c_inst_t mock_i2c0;
#define i2c0 (&mock_i2c0)

unsigned i2c_init(i2c_inst_t *i2c, unsigned baudrate);
int i2c_write_timeout_us(i2c_inst_t *i2c, uint8_t address,
                         const uint8_t *data, size_t length,
                         bool nostop, uint timeout_us);
