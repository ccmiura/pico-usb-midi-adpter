#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "midi_route.h"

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
