#include "midi_recovery.h"

#include <stdio.h>

static unsigned int checks;
static bool failed;

static void expect(midi_recovery_action_t actual, midi_recovery_action_t expected,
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

static void expect_bool(bool actual, bool expected, const char *message) {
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
    expect(midi_recovery_decide(true, false, false), MIDI_RECOVERY_COMPLETE,
           "successful transfer completes without stall clearing");
    expect(midi_recovery_decide(false, false, false), MIDI_RECOVERY_RETRY,
           "ordinary transfer failure is retried");
    expect(midi_recovery_decide(false, true, true), MIDI_RECOVERY_RETRY,
           "stalled transfer retries after successful clear");
    expect(midi_recovery_decide(false, true, false), MIDI_RECOVERY_BLOCKED,
           "stalled transfer blocks when clear fails");
    expect_bool(midi_recovery_should_retry_clear(1, 3), true,
           "STALL clear retries before the attempt limit");
    expect_bool(midi_recovery_should_retry_clear(2, 3), true,
           "STALL clear allows the final configured attempt");
    expect_bool(midi_recovery_should_retry_clear(3, 3), false,
           "STALL clear stops at the attempt limit");
    return failed ? 1 : 0;
}
