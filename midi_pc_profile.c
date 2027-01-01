#include "midi_pc_profile.h"

enum { MIDI_MAX_CABLES = 6 };

static bool is_sc8850(uint16_t vid, uint16_t pid) {
    return vid == 0x0582u && pid == 0x0003u;
}

static bool is_um1(uint16_t vid, uint16_t pid) {
    return vid == 0x0582u && (pid == 0x0009u || pid == 0x0052u);
}

bool midi_pc_profile_get_cable_counts(uint16_t vid, uint16_t pid,
                                      uint8_t downstream_input_cables,
                                      uint8_t downstream_output_cables,
                                      uint8_t *pc_input_cables,
                                      uint8_t *pc_output_cables) {
    if (pc_input_cables == 0 || pc_output_cables == 0) return false;

    if (is_sc8850(vid, pid)) {
        *pc_input_cables = 2u;
        *pc_output_cables = 6u;
        return true;
    }

    if (is_um1(vid, pid)) {
        *pc_input_cables = 1u;
        *pc_output_cables = 1u;
        return true;
    }

    if (downstream_input_cables == 0u || downstream_output_cables == 0u ||
        downstream_input_cables > MIDI_MAX_CABLES ||
        downstream_output_cables > MIDI_MAX_CABLES) return false;
    *pc_input_cables = downstream_input_cables;
    *pc_output_cables = downstream_output_cables;
    return true;
}

bool midi_pc_profile_map_input_cable(uint16_t vid, uint16_t pid,
                                     uint8_t downstream_cable,
                                     uint8_t pc_input_cables,
                                     uint8_t *pc_cable) {
    if (pc_cable == 0) return false;
    if (is_sc8850(vid, pid)) {
        if (downstream_cable == 4u) {
            *pc_cable = 0u;
            return pc_input_cables > 0u;
        }
        if (downstream_cable == 5u) {
            *pc_cable = 1u;
            return pc_input_cables > 1u;
        }
        return false;
    }

    if (downstream_cable >= pc_input_cables) return false;
    *pc_cable = downstream_cable;
    return true;
}

