#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "midi_route.h"

typedef struct {
    uint8_t number;
    uint8_t alternate;
    uint8_t class_code;
    uint8_t subclass;
    uint8_t protocol;
    uint8_t endpoint_count;
    uint16_t descriptor_length;
} midi_host_interface_observation_t;

typedef struct {
    uint32_t interface_calls;
    uint32_t midi_candidates;
    uint32_t parse_failures;
    uint32_t endpoint_open_failures;
    uint32_t opened;
    uint32_t last_interface;
    uint32_t last_alternate;
    uint32_t last_endpoint_count;
    uint32_t last_descriptor_length;
    midi_host_interface_observation_t interfaces[8];
} midi_host_diagnostics_t;

// Queue complete USB-MIDI 1.0 event packets without changing their cable/CIN.
midi_route_result_t midi_host_send_packet(const uint8_t packet[4]);
bool midi_host_receive_packet(uint8_t packet[4]);
bool midi_host_send_ready(void);
void midi_host_discard_received(void);
void midi_host_reset_pc_session(void);

// Called only from the PIO-USB/TinyUSB host core.
void midi_host_task(void);

bool midi_host_get_info(uint8_t *interface_number, uint8_t *input_cables,
                        uint8_t *output_cables,
                        uint8_t *endpoint_in, uint8_t *endpoint_out);
void midi_host_get_diagnostics(midi_host_diagnostics_t *diagnostics);
