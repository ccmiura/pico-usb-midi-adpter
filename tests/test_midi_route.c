#include "midi_route.h"

#include <stdio.h>

static unsigned int checks;
static bool failed;

static void expect(midi_route_result_t actual, midi_route_result_t expected,
                   const char *message) {
    ++checks;
    if (actual != expected) {
        fprintf(stderr, "not ok %u: %s (got %d, expected %d)\n",
                checks, message, actual, expected);
        failed = true;
    } else {
        printf("ok %u: %s\n", checks, message);
    }
}

int main(void) {
    expect(midi_route_decide(false, true, 0, 6), MIDI_ROUTE_RETRY,
           "inactive downstream keeps packet pending");
    expect(midi_route_decide(true, false, 0, 6), MIDI_ROUTE_RETRY,
           "full queue keeps supported packet pending");
    expect(midi_route_decide(true, true, 0, 6), MIDI_ROUTE_QUEUED,
           "supported packet with queue space is admitted");
    expect(midi_route_decide(true, true, 1, 1), MIDI_ROUTE_UNSUPPORTED,
           "unsupported UM-1 cable is reported for deliberate discard");
    expect(midi_route_decide(true, false, 1, 1), MIDI_ROUTE_UNSUPPORTED,
           "unsupported cable is not held behind queue backpressure");
    return failed ? 1 : 0;
}
