#include "midi_host_descriptor.h"

#include <stdio.h>

static unsigned int checks;
static bool failed;

static void expect(bool condition, const char *message) {
    ++checks;
    if (!condition) {
        fprintf(stderr, "not ok %u: %s\n", checks, message);
        failed = true;
    } else {
        printf("ok %u: %s\n", checks, message);
    }
}

static const uint8_t generic_interface[] = {
    9, 4, 4, 0, 2, 1, 3, 0, 0,
    7, 5, 0x01, 2, 64, 0, 0,
    5, 0x25, 1, 1, 1,
    7, 5, 0x81, 2, 64, 0, 0,
    5, 0x25, 1, 1, 2,
};

static const uint8_t sc8850_interface[] = {
    9, 4, 2, 0, 2, 0xff, 0xff, 0, 0,
    7, 5, 0x02, 2, 64, 0, 0,
    7, 5, 0x82, 2, 64, 0, 0,
};

int main(void) {
    midi_host_interface_info_t info = {0};
    expect(midi_host_parse_interface(0x1234, 0x5678, generic_interface,
                                     sizeof generic_interface, &info),
           "parses generic MIDI streaming interface");
    expect(info.interface_number == 4 && info.endpoint_out == 0x01 &&
           info.endpoint_in == 0x81 && info.input_cables == 1 &&
           info.output_cables == 1 && info.endpoint_size_in == 64,
           "extracts interface, endpoints, packet size, and cable counts");

    expect(midi_host_parse_interface(0x0582, 0x0003, sc8850_interface,
                                     sizeof sc8850_interface, &info),
           "parses SC-8850 vendor-specific fixed endpoint interface");
    expect(info.interface_number == 2 && info.input_cables == 6 &&
           info.output_cables == 6,
           "uses SC-8850 profile cable counts");
    expect(!midi_host_parse_interface(0x1234, 0x5678, sc8850_interface,
                                      sizeof sc8850_interface, &info),
           "does not accept vendor-specific MIDI interface without a fixed profile");

    uint8_t followed_by_other_interface[sizeof generic_interface + 16];
    for (size_t i = 0; i < sizeof generic_interface; ++i) {
        followed_by_other_interface[i] = generic_interface[i];
    }
    const uint8_t other_interface[] = {
        9, 4, 5, 0, 1, 1, 3, 0, 0,
        7, 5, 0x83, 2, 64, 0, 0,
    };
    for (size_t i = 0; i < sizeof other_interface; ++i) {
        followed_by_other_interface[sizeof generic_interface + i] = other_interface[i];
    }
    expect(midi_host_parse_interface(0x1234, 0x5678, followed_by_other_interface,
                                     sizeof followed_by_other_interface, &info),
           "stops parsing at the next interface");
    expect(info.endpoint_in == 0x81 && info.endpoint_out == 0x01,
           "does not bind an endpoint from a later interface");

    expect(!midi_host_parse_interface(0x1234, 0x5678, generic_interface,
                                      sizeof generic_interface, NULL),
           "rejects null result output");
    expect(!midi_host_parse_interface(0x1234, 0x5678, generic_interface, 8, &info),
           "rejects truncated interface descriptor");

    uint8_t wrong_class[sizeof generic_interface];
    for (size_t i = 0; i < sizeof generic_interface; ++i) wrong_class[i] = generic_interface[i];
    wrong_class[5] = 3;
    expect(!midi_host_parse_interface(0x1234, 0x5678, wrong_class,
                                      sizeof wrong_class, &info),
           "rejects non-audio interface");

    uint8_t unexpected_endpoint_count[sizeof generic_interface];
    for (size_t i = 0; i < sizeof generic_interface; ++i) {
        unexpected_endpoint_count[i] = generic_interface[i];
    }
    unexpected_endpoint_count[4] = 3;
    expect(!midi_host_parse_interface(0x1234, 0x5678, unexpected_endpoint_count,
                                      sizeof unexpected_endpoint_count, &info),
           "rejects interface endpoint counts outside the supported pair");

    uint8_t endpoint_zero[sizeof generic_interface];
    for (size_t i = 0; i < sizeof generic_interface; ++i) {
        endpoint_zero[i] = generic_interface[i];
    }
    endpoint_zero[11] = 0x00;
    expect(!midi_host_parse_interface(0x1234, 0x5678, endpoint_zero,
                                      sizeof endpoint_zero, &info),
           "rejects endpoint zero on a MIDI data interface");

    uint8_t reserved_endpoint_bits[sizeof generic_interface];
    for (size_t i = 0; i < sizeof generic_interface; ++i) {
        reserved_endpoint_bits[i] = generic_interface[i];
    }
    reserved_endpoint_bits[11] = 0x11;
    expect(!midi_host_parse_interface(0x1234, 0x5678, reserved_endpoint_bits,
                                      sizeof reserved_endpoint_bits, &info),
           "rejects reserved endpoint address bits");

    uint8_t non_bulk_endpoint[sizeof generic_interface];
    for (size_t i = 0; i < sizeof generic_interface; ++i) {
        non_bulk_endpoint[i] = generic_interface[i];
    }
    non_bulk_endpoint[12] = 3;
    expect(!midi_host_parse_interface(0x1234, 0x5678, non_bulk_endpoint,
                                      sizeof non_bulk_endpoint, &info),
           "rejects non-bulk MIDI endpoints");

    uint8_t duplicate_endpoint[sizeof generic_interface + 7];
    for (size_t i = 0; i < sizeof generic_interface; ++i) {
        duplicate_endpoint[i] = generic_interface[i];
    }
    const uint8_t duplicate_in[] = {7, 5, 0x82, 2, 64, 0, 0};
    for (size_t i = 0; i < sizeof duplicate_in; ++i) {
        duplicate_endpoint[sizeof generic_interface + i] = duplicate_in[i];
    }
    expect(!midi_host_parse_interface(0x1234, 0x5678, duplicate_endpoint,
                                      sizeof duplicate_endpoint, &info),
           "rejects duplicate endpoint direction before next interface");

    return failed ? 1 : 0;
}
