#include "tusb.h"

#define USB_VID 0xCAFE
#define USB_PID 0x4067
#define USB_BCD 0x0100
#define MIDI_CABLES 6
#define MIDI_DESC_LEN (TUD_MIDI_DESC_HEAD_LEN + \
    MIDI_CABLES * TUD_MIDI_DESC_JACK_LEN + \
    2 * TUD_MIDI_DESC_EP_LEN(MIDI_CABLES))

enum {
    ITF_CDC = 0,
    ITF_MIDI_AC = 2,
    ITF_COUNT = 4,
    EP_CDC_NOTIFY = 0x81,
    EP_CDC_OUT = 0x02,
    EP_CDC_IN = 0x82,
    EP_MIDI_OUT = 0x03,
    EP_MIDI_IN = 0x83,
};

#define MIDI_JACKS \
    TUD_MIDI_DESC_JACK_DESC(1, 6), \
    TUD_MIDI_DESC_JACK_DESC(2, 7), \
    TUD_MIDI_DESC_JACK_DESC(3, 8), \
    TUD_MIDI_DESC_JACK_DESC(4, 9), \
    TUD_MIDI_DESC_JACK_DESC(5, 10), \
    TUD_MIDI_DESC_JACK_DESC(6, 11)

#define MIDI_OUT_EP_JACKS \
    TUD_MIDI_JACKID_IN_EMB(1), TUD_MIDI_JACKID_IN_EMB(2), \
    TUD_MIDI_JACKID_IN_EMB(3), TUD_MIDI_JACKID_IN_EMB(4), \
    TUD_MIDI_JACKID_IN_EMB(5), TUD_MIDI_JACKID_IN_EMB(6)

#define MIDI_IN_EP_JACKS \
    TUD_MIDI_JACKID_OUT_EMB(1), TUD_MIDI_JACKID_OUT_EMB(2), \
    TUD_MIDI_JACKID_OUT_EMB(3), TUD_MIDI_JACKID_OUT_EMB(4), \
    TUD_MIDI_JACKID_OUT_EMB(5), TUD_MIDI_JACKID_OUT_EMB(6)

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

uint8_t const *tud_descriptor_device_cb(void) {
    return (uint8_t const *)&device_descriptor;
}

static const uint8_t configuration_descriptor[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_COUNT, 0,
        TUD_CONFIG_DESC_LEN + TUD_CDC_DESC_LEN + MIDI_DESC_LEN,
        0, 100),
    TUD_CDC_DESCRIPTOR(ITF_CDC, 4, EP_CDC_NOTIFY, 8,
        EP_CDC_OUT, EP_CDC_IN, 64),
    TUD_MIDI_DESC_HEAD(ITF_MIDI_AC, 5, MIDI_CABLES),
    MIDI_JACKS,
    TUD_MIDI_DESC_EP(EP_MIDI_OUT, 64, MIDI_CABLES),
    MIDI_OUT_EP_JACKS,
    TUD_MIDI_DESC_EP(EP_MIDI_IN, 64, MIDI_CABLES),
    MIDI_IN_EP_JACKS,
};

_Static_assert(sizeof(configuration_descriptor) ==
               TUD_CONFIG_DESC_LEN + TUD_CDC_DESC_LEN + MIDI_DESC_LEN,
               "configuration descriptor size mismatch");

uint8_t const *tud_descriptor_configuration_cb(uint8_t index) {
    (void)index;
    return configuration_descriptor;
}

static const char *const strings[] = {
    "",
    "Prototype",
    "MIDI Bridge Probe",
    "RP2350-USB-A-PROBE",
    "USB Diagnostic",
    "USB MIDI Probe",
    "SC-8850 PART A",
    "SC-8850 PART B",
    "SC-8850 PART C",
    "SC-8850 PART D",
    "SC-8850 MIDI OUT 1",
    "SC-8850 MIDI OUT 2",
};

uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
    (void)langid;
    static uint16_t descriptor[32];
    uint8_t length;

    if (index >= sizeof(strings) / sizeof(strings[0])) return NULL;
    if (index == 0) {
        descriptor[1] = 0x0409;
        length = 1;
    } else {
        const char *value = strings[index];
        length = 0;
        while (value[length] != '\0' && length < 31) {
            descriptor[length + 1] = (uint8_t)value[length];
            ++length;
        }
    }
    descriptor[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2 * length + 2));
    return descriptor;
}
