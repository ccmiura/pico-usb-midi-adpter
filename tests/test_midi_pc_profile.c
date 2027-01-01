#include "midi_pc_profile.h"

#include <stdio.h>

static unsigned checks;
static bool failed;

static void expect(bool actual, bool expected, const char *message) {
    ++checks;
    if (actual != expected) {
        fprintf(stderr, "not ok %u: %s\n", checks, message);
        failed = true;
    } else {
        printf("ok %u: %s\n", checks, message);
    }
}

static void expect_counts(uint16_t vid, uint16_t pid,
                          uint8_t host_in, uint8_t host_out,
                          uint8_t expected_in, uint8_t expected_out,
                          const char *message) {
    uint8_t pc_in = 0;
    uint8_t pc_out = 0;
    bool valid = midi_pc_profile_get_cable_counts(
        vid, pid, host_in, host_out, &pc_in, &pc_out);
    expect(valid && pc_in == expected_in && pc_out == expected_out,
           true, message);
}

static void expect_map(uint16_t vid, uint16_t pid, uint8_t source,
                       uint8_t pc_count, bool expected_valid,
                       uint8_t expected_pc, const char *message) {
    uint8_t pc = 0xffu;
    bool valid = midi_pc_profile_map_input_cable(
        vid, pid, source, pc_count, &pc);
    expect(valid == expected_valid && (!valid || pc == expected_pc),
           true, message);
}

int main(void) {
    expect_counts(0x0582u, 0x0003u, 6u, 6u, 2u, 6u,
                  "SC-8850 exposes two input and six output cables to the PC");
    expect_counts(0x0582u, 0x0009u, 1u, 1u, 1u, 1u,
                  "UM-1 legacy PID remains one input and one output");
    expect_counts(0x0582u, 0x0052u, 1u, 1u, 1u, 1u,
                  "UM-1 observed PID remains one input and one output");
    expect_counts(0xcafeu, 0x4067u, 3u, 2u, 3u, 2u,
                  "generic devices keep their reported cable counts");

    expect_map(0x0582u, 0x0003u, 4u, 2u, true, 0u,
               "SC-8850 downstream cable 4 maps to PC input 0");
    expect_map(0x0582u, 0x0003u, 5u, 2u, true, 1u,
               "SC-8850 downstream cable 5 maps to PC input 1");
    expect_map(0x0582u, 0x0003u, 0u, 3u, false, 0u,
               "unidentified SC-8850 input cable remains unmapped");
    expect_map(0x0582u, 0x0003u, 3u, 2u, false, 0u,
               "SC-8850 other downstream input cables are rejected");
    expect_map(0x0582u, 0x0009u, 0u, 1u, true, 0u,
               "UM-1 input cable 0 remains unchanged");
    expect_map(0x0582u, 0x0009u, 1u, 1u, false, 0u,
               "UM-1 has no second input cable");

    return failed ? 1 : 0;
}
