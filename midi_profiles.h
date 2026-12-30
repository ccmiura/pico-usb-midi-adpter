#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint8_t input_cables;
    uint8_t output_cables;
} midi_profile_cables_t;

// Returns true only when VID, PID, and interface all match a fixed profile.
bool midi_profile_get_fixed_cables(uint16_t vid, uint16_t pid,
                                   uint8_t interface_number,
                                   midi_profile_cables_t *cables);
