#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef uint64_t absolute_time_t;
absolute_time_t make_timeout_time_ms(uint32_t delay_ms);
bool time_reached(absolute_time_t time);
void gpio_set_function(unsigned pin, unsigned function);
void gpio_pull_up(unsigned pin);

#define GPIO_FUNC_I2C 3u
