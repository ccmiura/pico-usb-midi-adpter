#include "midi_route.h"

midi_route_result_t midi_route_decide(bool downstream_active, bool queue_has_space,
                                      uint8_t cable_number, uint8_t output_cables) {
    if (!downstream_active) return MIDI_ROUTE_RETRY;
    if (cable_number >= output_cables) return MIDI_ROUTE_UNSUPPORTED;
    if (!queue_has_space) return MIDI_ROUTE_RETRY;
    return MIDI_ROUTE_QUEUED;
}
