#include "midi_recovery.h"

midi_recovery_action_t midi_recovery_decide(bool transfer_succeeded,
                                            bool transfer_stalled,
                                            bool stall_clear_succeeded) {
    if (transfer_succeeded) return MIDI_RECOVERY_COMPLETE;
    if (transfer_stalled && !stall_clear_succeeded) return MIDI_RECOVERY_BLOCKED;
    return MIDI_RECOVERY_RETRY;
}

bool midi_recovery_should_retry_clear(unsigned int attempts, unsigned int max_attempts) {
    return attempts < max_attempts;
}
