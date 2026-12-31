#include "midi_profiles.h"

#include <stdio.h>

static unsigned int checks;
static bool failed;

static void expect_profile(uint16_t vid, uint16_t pid, uint8_t interface_number,
                           bool expected_found, uint8_t expected_in,
                           uint8_t expected_out) {
    midi_profile_cables_t cables = { 0, 0 };
    bool found = midi_profile_get_fixed_cables(vid, pid, interface_number, &cables);
    ++checks;
    if (found != expected_found ||
        (found && (cables.input_cables != expected_in ||
                   cables.output_cables != expected_out))) {
        fprintf(stderr,
                "profile mismatch for %04x:%04x interface %u: found=%d cables=%u/%u\n",
                vid, pid, interface_number, found,
                cables.input_cables, cables.output_cables);
        failed = true;
        return;
    }
    printf("ok %u\n", checks);
}

int main(void) {
    expect_profile(0x0582, 0x0003, 2, true, 6, 6);
    expect_profile(0x0582, 0x0009, 2, true, 1, 1);
    expect_profile(0x0582, 0x0003, 1, false, 0, 0);
    expect_profile(0x0582, 0x0009, 3, false, 0, 0);
    expect_profile(0x1234, 0x0003, 2, false, 0, 0);
    expect_profile(0x0582, 0xffff, 2, false, 0, 0);
    ++checks;
    if (midi_profile_get_fixed_cables(0x0582, 0x0003, 2, NULL)) {
        fputs("null output must be rejected\n", stderr);
        failed = true;
    } else {
        printf("ok %u\n", checks);
    }
    return failed ? 1 : 0;
}
