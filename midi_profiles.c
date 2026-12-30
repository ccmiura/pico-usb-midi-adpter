#include "midi_profiles.h"

typedef struct {
    uint16_t vid;
    uint16_t pid;
    uint8_t interface_number;
    midi_profile_cables_t cables;
} midi_device_profile_t;

// Layouts documented by Linux snd-usb-audio's fixed-endpoint quirks.
static const midi_device_profile_t fixed_profiles[] = {
    { 0x0582, 0x0003, 2, { 6, 6 } }, // Roland SC-8850
    { 0x0582, 0x0009, 2, { 1, 1 } }, // Edirol UM-1
};

bool midi_profile_get_fixed_cables(uint16_t vid, uint16_t pid,
                                   uint8_t interface_number,
                                   midi_profile_cables_t *cables) {
    if (cables == 0) return false;

    for (unsigned int i = 0;
         i < sizeof(fixed_profiles) / sizeof(fixed_profiles[0]); ++i) {
        const midi_device_profile_t *profile = &fixed_profiles[i];
        if (profile->vid == vid && profile->pid == pid &&
            profile->interface_number == interface_number) {
            *cables = profile->cables;
            return true;
        }
    }
    return false;
}
