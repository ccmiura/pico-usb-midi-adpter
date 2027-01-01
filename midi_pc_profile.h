#pragma once

#include <stdbool.h>
#include <stdint.h>

bool midi_pc_profile_get_cable_counts(uint16_t vid, uint16_t pid,
                                      uint8_t downstream_input_cables,
                                      uint8_t downstream_output_cables,
                                      uint8_t *pc_input_cables,
                                      uint8_t *pc_output_cables);

bool midi_pc_profile_map_input_cable(uint16_t vid, uint16_t pid,
                                     uint8_t downstream_cable,
                                     uint8_t pc_input_cables,
                                     uint8_t *pc_cable);

