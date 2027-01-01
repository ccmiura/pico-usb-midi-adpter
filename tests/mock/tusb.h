#pragma once

#include <stdint.h>

#define CFG_TUD_ENDPOINT0_SIZE 64u
#define TUSB_DESC_DEVICE 1u
#define TUSB_DESC_STRING 3u
#define TUSB_CLASS_MISC 0xefu
#define MISC_SUBCLASS_COMMON 2u
#define MISC_PROTOCOL_IAD 1u

typedef struct __attribute__((packed)) {
    uint8_t bLength;
    uint8_t bDescriptorType;
    uint16_t bcdUSB;
    uint8_t bDeviceClass;
    uint8_t bDeviceSubClass;
    uint8_t bDeviceProtocol;
    uint8_t bMaxPacketSize0;
    uint16_t idVendor;
    uint16_t idProduct;
    uint16_t bcdDevice;
    uint8_t iManufacturer;
    uint8_t iProduct;
    uint8_t iSerialNumber;
    uint8_t bNumConfigurations;
} tusb_desc_device_t;
