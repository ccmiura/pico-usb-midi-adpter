#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    MIDI_ROUTE_QUEUED,
    MIDI_ROUTE_RETRY,
    MIDI_ROUTE_UNSUPPORTED,
} midi_route_result_t;

midi_route_result_t midi_route_decide(bool downstream_active, bool queue_has_space,
                                      uint8_t cable_number, uint8_t output_cables);
