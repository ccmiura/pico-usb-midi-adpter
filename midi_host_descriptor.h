#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint8_t interface_number;
    uint8_t endpoint_in;
    uint8_t endpoint_out;
    uint8_t input_cables;
    uint8_t output_cables;
    uint16_t endpoint_size_in;
    uint16_t endpoint_size_out;
    size_t endpoint_in_offset;
    size_t endpoint_out_offset;
} midi_host_interface_info_t;

// Parse one USB Audio MIDI Streaming interface starting at its interface descriptor.
bool midi_host_parse_interface(uint16_t vid, uint16_t pid,
                               const uint8_t *descriptors, size_t length,
                               midi_host_interface_info_t *info);
