#include "usb_descriptors.h"

#include <stdbool.h>
#include <string.h>
#include "midi_pc_profile.h"
#include "tusb.h"

#define USB_VID 0xCAFE
#define USB_PID 0x4067
#define USB_BCD 0x0100

enum {
    ITF_CDC = 0,
    ITF_MIDI_AC = 2,
    ITF_MIDI_STREAMING = 3,
    ITF_COUNT = 4,
    EP_CDC_NOTIFY = 0x81,
    EP_CDC_OUT = 0x02,
    EP_CDC_IN = 0x82,
    EP_MIDI_OUT = 0x03,
    EP_MIDI_IN = 0x83,
    MIDI_MAX_CABLES = 6,
    MIDI_HEADER_LENGTH = 34,
    MIDI_JACK_PAIR_LENGTH = 30,
    MIDI_ENDPOINT_BASE_LENGTH = 13,
    CONFIGURATION_MAX_LENGTH = 9 + 66 + MIDI_HEADER_LENGTH +
        MIDI_MAX_CABLES * MIDI_JACK_PAIR_LENGTH +
        2 * (MIDI_ENDPOINT_BASE_LENGTH + MIDI_MAX_CABLES),
};

static const tusb_desc_device_t device_descriptor = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = TUSB_CLASS_MISC,
    .bDeviceSubClass = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = USB_VID,
    .idProduct = USB_PID,
    .bcdDevice = USB_BCD,
    .iManufacturer = 1,
    .iProduct = 2,
    .iSerialNumber = 3,
    .bNumConfigurations = 1,
};

static uint8_t configuration_descriptor[CONFIGURATION_MAX_LENGTH];
static size_t configuration_length;
static uint8_t descriptor_input_cables;
static uint8_t descriptor_output_cables;
static uint16_t descriptor_vid;
static uint16_t descriptor_pid;

static const uint8_t cdc_descriptor[] = {
    8, 0x0b, ITF_CDC, 2, 2, 2, 0, 0,
    9, 0x04, ITF_CDC, 0, 1, 2, 2, 0, 4,
    5, 0x24, 0, 0x20, 0x01,
    5, 0x24, 1, 0, ITF_CDC + 1,
    4, 0x24, 2, 6,
    5, 0x24, 6, ITF_CDC, ITF_CDC + 1,
    7, 0x05, EP_CDC_NOTIFY, 3, 8, 0, 16,
    9, 0x04, ITF_CDC + 1, 0, 2, 0x0a, 0, 0, 0,
    7, 0x05, EP_CDC_OUT, 2, 64, 0, 0,
    7, 0x05, EP_CDC_IN, 2, 64, 0, 0,
};

static const char *const strings[] = {
    "",
    "Prototype",
    "MIDI Bridge Probe",
    "RP2350-USB-A-PROBE",
    "USB Diagnostic",
    "USB MIDI Adapter",
    "MIDI PORT 1",
    "MIDI PORT 2",
    "MIDI PORT 3",
    "MIDI PORT 4",
    "MIDI PORT 5",
    "MIDI PORT 6",
    "SC-8850 MIDI IN 1",
    "SC-8850 MIDI IN 2",
};

static const char *const sc8850_output_strings[MIDI_MAX_CABLES] = {
    "SC-8850 PART A",
    "SC-8850 PART B",
    "SC-8850 PART C",
    "SC-8850 PART D",
    "SC-8850 MIDI OUT 1",
    "SC-8850 MIDI OUT 2",
};

static const char *profile_serial_number(void) {
    if (descriptor_vid != 0x0582u) return strings[3];
    if (descriptor_pid == 0x0003u) return "RP2350-SC8850-R5";
    if (descriptor_pid == 0x0009u || descriptor_pid == 0x0052u)
        return "RP2350-UM1-R4";
    return strings[3];
}

static void append_byte(size_t *offset, uint8_t value) {
    configuration_descriptor[(*offset)++] = value;
}

static void append_word(size_t *offset, uint16_t value) {
    append_byte(offset, (uint8_t)(value & 0xffu));
    append_byte(offset, (uint8_t)(value >> 8u));
}

static void append_output_jack(size_t *offset, uint8_t embedded_in,
                               uint8_t external_out,
                               uint8_t string_index) {
    const uint8_t descriptors[] = {
        6, 0x24, 2, 1, embedded_in, string_index,
        9, 0x24, 3, 2, external_out, 1, embedded_in, 1, string_index,
    };
    memcpy(&configuration_descriptor[*offset], descriptors, sizeof descriptors);
    *offset += sizeof descriptors;
}

static void append_input_jack(size_t *offset, uint8_t external_in,
                              uint8_t embedded_out,
                              uint8_t string_index) {
    const uint8_t descriptors[] = {
        6, 0x24, 2, 2, external_in, string_index,
        9, 0x24, 3, 1, embedded_out, 1, external_in, 1, string_index,
    };
    memcpy(&configuration_descriptor[*offset], descriptors, sizeof descriptors);
    *offset += sizeof descriptors;
}

static void append_midi_endpoint(size_t *offset, uint8_t endpoint,
                                 const uint8_t *jack_ids,
                                 uint8_t cable_count) {
    append_byte(offset, 9);
    append_byte(offset, 0x05);
    append_byte(offset, endpoint);
    append_byte(offset, 2);
    append_word(offset, 64);
    append_byte(offset, 0);
    append_byte(offset, 0);
    append_byte(offset, 0);

    append_byte(offset, (uint8_t)(4u + cable_count));
    append_byte(offset, 0x25);
    append_byte(offset, 1);
    append_byte(offset, cable_count);
    for (uint8_t cable = 0; cable < cable_count; ++cable) {
        append_byte(offset, jack_ids[cable]);
    }
}

static void build_configuration(uint16_t vid, uint16_t pid,
                                uint8_t input_cables, uint8_t output_cables) {
    size_t offset = 0;
    bool sc8850 = vid == 0x0582u && pid == 0x0003u;
    uint8_t output_jack_ids[MIDI_MAX_CABLES];
    uint8_t input_jack_ids[MIDI_MAX_CABLES];
    uint8_t next_jack_id = 1u;

    const uint8_t config_header[] = {
        9, 0x02, 0, 0, ITF_COUNT, 1, 0, 0x80, 50,
    };
    memcpy(&configuration_descriptor[offset], config_header,
           sizeof config_header);
    offset += sizeof config_header;
    memcpy(&configuration_descriptor[offset], cdc_descriptor,
           sizeof cdc_descriptor);
    offset += sizeof cdc_descriptor;

    const uint8_t midi_header[] = {
        9, 0x04, ITF_MIDI_AC, 0, 0, 1, 1, 0, 5,
        9, 0x24, 1, 0, 1, 9, 0, 1, ITF_MIDI_STREAMING,
        9, 0x04, ITF_MIDI_STREAMING, 0, 2, 1, 3, 0, 0,
        7, 0x24, 1, 0, 1, 0, 0,
    };
    memcpy(&configuration_descriptor[offset], midi_header,
           sizeof midi_header);
    offset += sizeof midi_header;

    uint16_t midi_streaming_length = (uint16_t)(7u +
        (uint16_t)(input_cables + output_cables) *
            (MIDI_JACK_PAIR_LENGTH / 2u) +
        4u + output_cables + 4u + input_cables);
    configuration_descriptor[offset - 2u] = (uint8_t)(midi_streaming_length & 0xffu);
    configuration_descriptor[offset - 1u] = (uint8_t)(midi_streaming_length >> 8u);

    for (uint8_t cable = 0; cable < output_cables; ++cable) {
        uint8_t embedded_in = next_jack_id++;
        uint8_t external_out = next_jack_id++;
        output_jack_ids[cable] = embedded_in;
        append_output_jack(&offset, embedded_in, external_out,
                           (uint8_t)(6u + cable));
    }
    for (uint8_t cable = 0; cable < input_cables; ++cable) {
        uint8_t external_in = next_jack_id++;
        uint8_t embedded_out = next_jack_id++;
        uint8_t string_index = sc8850
            ? (uint8_t)(12u + cable)
            : (uint8_t)(6u + cable);
        input_jack_ids[cable] = embedded_out;
        append_input_jack(&offset, external_in, embedded_out, string_index);
    }
    append_midi_endpoint(&offset, EP_MIDI_OUT, output_jack_ids,
                         output_cables);
    append_midi_endpoint(&offset, EP_MIDI_IN, input_jack_ids,
                         input_cables);

    configuration_length = offset;
    configuration_descriptor[2] = (uint8_t)(offset & 0xffu);
    configuration_descriptor[3] = (uint8_t)(offset >> 8u);
    descriptor_input_cables = input_cables;
    descriptor_output_cables = output_cables;
    descriptor_vid = vid;
    descriptor_pid = pid;
}

uint8_t const *tud_descriptor_device_cb(void) {
    return (uint8_t const *)&device_descriptor;
}

uint8_t const *tud_descriptor_configuration_cb(uint8_t index) {
    return index == 0u && configuration_length != 0u
        ? configuration_descriptor : NULL;
}

bool usb_descriptors_set_midi_profile(uint16_t vid, uint16_t pid,
                                      uint8_t downstream_input_cables,
                                      uint8_t downstream_output_cables) {
    uint8_t input_cables = 0u;
    uint8_t output_cables = 0u;
    if (!midi_pc_profile_get_cable_counts(vid, pid, downstream_input_cables,
                                          downstream_output_cables,
                                          &input_cables, &output_cables) ||
        input_cables > MIDI_MAX_CABLES || output_cables > MIDI_MAX_CABLES) {
        return false;
    }
    if (input_cables == descriptor_input_cables &&
        output_cables == descriptor_output_cables && vid == descriptor_vid &&
        pid == descriptor_pid) return false;
    build_configuration(vid, pid, input_cables, output_cables);
    return true;
}

uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
    (void)langid;
    static uint16_t descriptor[32];
    uint8_t length;

    if (descriptor_vid == 0x0582u && descriptor_pid == 0x0003u &&
        index >= 6u && index < 12u) {
        const char *value = sc8850_output_strings[index - 6u];
        length = 0;
        while (value[length] != '\0' && length < 31u) {
            descriptor[length + 1u] = (uint8_t)value[length];
            ++length;
        }
        descriptor[0] = (uint16_t)((TUSB_DESC_STRING << 8u) | (2u * length + 2u));
        return descriptor;
    }
    if (index >= sizeof(strings) / sizeof(strings[0])) return NULL;
    if (index == 0u) {
        descriptor[1] = 0x0409;
        length = 1;
    } else {
        const char *value = index == 3u ? profile_serial_number() : strings[index];
        length = 0;
        while (value[length] != '\0' && length < 31u) {
            descriptor[length + 1u] = (uint8_t)value[length];
            ++length;
        }
    }
    descriptor[0] = (uint16_t)((TUSB_DESC_STRING << 8u) | (2u * length + 2u));
    return descriptor;
}
