#pragma once

#include <stdbool.h>
#include <stdint.h>

// I2C0 on the RP2350-USB-A: GP28 = SDA, GP29 = SCL.
#define OLED_I2C_PORT i2c0
#define OLED_SDA_PIN 28u
#define OLED_SCL_PIN 29u
#define OLED_I2C_ADDRESS 0x3cu
#define OLED_I2C_BAUDRATE 100000u

void oled_init(void);
void oled_set_device(uint16_t vid, uint16_t pid, bool mounted, bool midi_open,
                     uint8_t input_cables, uint8_t output_cables);
void oled_midi_event(unsigned port, bool input_direction);
void oled_task(void);
