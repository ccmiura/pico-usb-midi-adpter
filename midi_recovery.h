#pragma once

#include <stdbool.h>

typedef enum {
    MIDI_RECOVERY_COMPLETE,
    MIDI_RECOVERY_RETRY,
    MIDI_RECOVERY_BLOCKED,
} midi_recovery_action_t;

// A stalled endpoint can retry only after the HCD reports that stall clearing succeeded.
midi_recovery_action_t midi_recovery_decide(bool transfer_succeeded,
                                            bool transfer_stalled,
                                            bool stall_clear_succeeded);

bool midi_recovery_should_retry_clear(unsigned int attempts, unsigned int max_attempts);
