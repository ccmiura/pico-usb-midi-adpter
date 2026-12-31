#include "midi_host_descriptor.h"

#include "midi_profiles.h"

#define USB_DESC_INTERFACE 0x04u
#define USB_DESC_ENDPOINT 0x05u
#define USB_DESC_CS_ENDPOINT 0x25u
#define USB_CLASS_AUDIO 0x01u
#define USB_SUBCLASS_MIDI_STREAMING 0x03u
#define USB_TRANSFER_TYPE_MASK 0x03u
#define USB_TRANSFER_TYPE_BULK 0x02u
#define MIDI_CS_ENDPOINT_GENERAL 0x01u
#define MIDI_MAX_ENDPOINT_SIZE 64u

bool midi_host_parse_interface(uint16_t vid, uint16_t pid,
                               const uint8_t *descriptors, size_t length,
                               midi_host_interface_info_t *info) {
    if (!descriptors || !info || length < 9u ||
        descriptors[0] < 9u || descriptors[1] != USB_DESC_INTERFACE ||
        descriptors[3] != 0u || descriptors[4] != 2u) {
        return false;
    }

    midi_host_interface_info_t parsed = {0};
    parsed.interface_number = descriptors[2];
    midi_profile_cables_t profile = {0};
    bool fixed_profile = midi_profile_get_fixed_cables(
        vid, pid, parsed.interface_number, &profile);
    bool standard_midi_streaming = descriptors[5] == USB_CLASS_AUDIO &&
                                   descriptors[6] == USB_SUBCLASS_MIDI_STREAMING;
    bool fixed_vendor_midi = fixed_profile && descriptors[5] == 0xffu &&
                             descriptors[6] == 0xffu && descriptors[7] == 0u;
    if (!standard_midi_streaming && !fixed_vendor_midi) return false;

    uint8_t previous_endpoint = 0;

    size_t offset = descriptors[0];
    while (offset < length) {
        size_t remaining = length - offset;
        if (remaining < 2u) return false;
        const uint8_t *descriptor = descriptors + offset;
        uint8_t descriptor_length = descriptor[0];
        if (descriptor_length < 2u || descriptor_length > remaining) return false;
        if (descriptor[1] == USB_DESC_INTERFACE) break;

        if (descriptor[1] == USB_DESC_ENDPOINT) {
            if (descriptor_length < 7u ||
                (descriptor[3] & USB_TRANSFER_TYPE_MASK) != USB_TRANSFER_TYPE_BULK ||
                (descriptor[2] & 0x70u) != 0u || (descriptor[2] & 0x0fu) == 0u) {
                return false;
            }
            uint16_t endpoint_size = (uint16_t)(descriptor[4] |
                ((uint16_t)(descriptor[5] & 0x07u) << 8));
            if (endpoint_size < 4u || endpoint_size > MIDI_MAX_ENDPOINT_SIZE) return false;
            previous_endpoint = descriptor[2];
            if ((previous_endpoint & 0x80u) != 0u) {
                if (parsed.endpoint_in != 0u) return false;
                parsed.endpoint_in = previous_endpoint;
                parsed.endpoint_size_in = endpoint_size;
                parsed.endpoint_in_offset = offset;
            } else {
                if (parsed.endpoint_out != 0u) return false;
                parsed.endpoint_out = previous_endpoint;
                parsed.endpoint_size_out = endpoint_size;
                parsed.endpoint_out_offset = offset;
            }
        } else if (!fixed_profile && descriptor[1] == USB_DESC_CS_ENDPOINT &&
                   descriptor_length >= 4u && descriptor[2] == MIDI_CS_ENDPOINT_GENERAL) {
            uint8_t cable_count = descriptor[3];
            if (cable_count > 16u || descriptor_length < (size_t)(4u + cable_count)) {
                return false;
            }
            if ((previous_endpoint & 0x80u) != 0u) parsed.input_cables = cable_count;
            else if (previous_endpoint != 0u) parsed.output_cables = cable_count;
        }
        offset += descriptor_length;
    }

    if (fixed_profile) {
        parsed.input_cables = profile.input_cables;
        parsed.output_cables = profile.output_cables;
    }
    if (parsed.endpoint_in == 0u || parsed.endpoint_out == 0u ||
        parsed.input_cables == 0u || parsed.output_cables == 0u) {
        return false;
    }
    *info = parsed;
    return true;
}
