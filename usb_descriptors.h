#pragma once

#include <stdbool.h>
#include <stdint.h>

// Returns true when the PC-facing MIDI descriptor changed.
bool usb_descriptors_set_midi_profile(uint16_t vid, uint16_t pid,
                                      uint8_t downstream_input_cables,
                                      uint8_t downstream_output_cables);
