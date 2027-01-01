#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "usb_descriptors.h"
#include "tusb.h"

uint8_t const *tud_descriptor_device_cb(void);
uint8_t const *tud_descriptor_configuration_cb(uint8_t index);
uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid);

static uint16_t le16(const uint8_t *bytes) {
    return (uint16_t)(bytes[0] | ((uint16_t)bytes[1] << 8u));
}

static void expect_string(uint8_t index, const char *expected) {
    const uint16_t *descriptor = tud_descriptor_string_cb(index, 0x0409u);
    assert(descriptor != NULL);
    size_t length = 0;
    while (expected[length] != '\0') {
        assert((descriptor[length + 1u] & 0xffu) ==
               (uint8_t)expected[length]);
        ++length;
    }
    assert((descriptor[0] & 0xffu) == 2u * length + 2u);
}

static void expect_cable_counts(uint8_t expected_in, uint8_t expected_out,
                                uint8_t expected_in_jack0,
                                uint8_t expected_in_jack1,
                                uint8_t expected_out_jack0,
                                uint8_t expected_out_jack_last) {
    const uint8_t *descriptor = tud_descriptor_configuration_cb(0);
    assert(descriptor != NULL);
    assert(le16(&descriptor[2]) >= 9u);
    assert(descriptor[4] == 4u);

    uint8_t found_in = 0;
    uint8_t found_out = 0;
    uint8_t in_jack0 = 0;
    uint8_t in_jack1 = 0;
    uint8_t out_jack0 = 0;
    uint8_t out_jack_last = 0;
    size_t midi_interface = 0;
    bool cdc_iad_protocol_is_zero = false;
    bool cdc_control_protocol_is_zero = false;
    for (size_t offset = 9u; offset < le16(&descriptor[2]);) {
        uint8_t length = descriptor[offset];
        assert(length >= 2u);
        if (descriptor[offset + 1u] == 4u && length >= 9u &&
            descriptor[offset + 2u] == 3u) {
            midi_interface = offset;
        }
        if (descriptor[offset + 1u] == 0x0bu && length == 8u &&
            descriptor[offset + 2u] == 0u) {
            cdc_iad_protocol_is_zero = descriptor[offset + 6u] == 0u;
        }
        if (descriptor[offset + 1u] == 4u && length == 9u &&
            descriptor[offset + 2u] == 0u && descriptor[offset + 5u] == 2u) {
            cdc_control_protocol_is_zero = descriptor[offset + 7u] == 0u;
        }
        if (descriptor[offset + 1u] == 5u && length == 9u &&
            offset + 12u < le16(&descriptor[2]) &&
            descriptor[offset + 9u] >= 4u &&
            descriptor[offset + 10u] == 0x25u) {
            uint8_t count = descriptor[offset + 12u];
            if (descriptor[offset + 2u] == 0x03u) {
                found_out = count;
                out_jack0 = descriptor[offset + 13u];
                out_jack_last = descriptor[offset + 12u + count];
            }
            if (descriptor[offset + 2u] == 0x83u) {
                found_in = count;
                in_jack0 = descriptor[offset + 13u];
                if (count > 1u) in_jack1 = descriptor[offset + 14u];
            }
        }
        offset += length;
    }
    assert(midi_interface != 0u);
    assert(cdc_iad_protocol_is_zero);
    assert(cdc_control_protocol_is_zero);
    assert(found_in == expected_in);
    assert(found_out == expected_out);
    assert(in_jack0 == expected_in_jack0);
    assert(in_jack1 == expected_in_jack1);
    assert(out_jack0 == expected_out_jack0);
    assert(out_jack_last == expected_out_jack_last);
    uint16_t midi_length = le16(&descriptor[midi_interface + 9u + 5u]);
    assert(midi_length == (uint16_t)(7u +
        15u * (expected_in + expected_out) +
        4u + expected_out + 4u + expected_in));
}

int main(void) {
    assert(tud_descriptor_device_cb() != NULL);
    assert(tud_descriptor_configuration_cb(1u) == NULL);
    assert(!usb_descriptors_set_midi_profile(0u, 0u, 0u, 1u));
    assert(!usb_descriptors_set_midi_profile(0u, 0u, 1u, 7u));

    assert(usb_descriptors_set_midi_profile(0u, 0u, 6u, 6u));
    expect_cable_counts(6u, 6u, 14u, 16u, 1u, 11u);
    expect_string(3u, "RP2350-USB-A-PROBE");
    assert(!usb_descriptors_set_midi_profile(0u, 0u, 6u, 6u));

    assert(usb_descriptors_set_midi_profile(0x0582u, 0x0003u, 6u, 6u));
    expect_cable_counts(2u, 6u, 14u, 16u, 1u, 11u);
    expect_string(3u, "RP2350-SC8850-R5");
    expect_string(6u, "SC-8850 PART A");
    expect_string(9u, "SC-8850 PART D");
    expect_string(10u, "SC-8850 MIDI OUT 1");
    expect_string(11u, "SC-8850 MIDI OUT 2");
    expect_string(12u, "SC-8850 MIDI IN 1");
    expect_string(13u, "SC-8850 MIDI IN 2");
    assert(usb_descriptors_set_midi_profile(0x0582u, 0x0009u, 1u, 1u));
    expect_cable_counts(1u, 1u, 4u, 0u, 1u, 1u);
    expect_string(3u, "RP2350-UM1-R4");
    assert(usb_descriptors_set_midi_profile(0u, 0u, 2u, 1u));
    expect_cable_counts(2u, 1u, 4u, 6u, 1u, 1u);

    expect_string(6u, "MIDI PORT 1");
    assert(usb_descriptors_set_midi_profile(0x0582u, 0x0003u, 6u, 6u));
    expect_string(6u, "SC-8850 PART A");
    expect_string(12u, "SC-8850 MIDI IN 1");
    return 0;
}
