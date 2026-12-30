#include "midi_host.h"
#include "midi_host_descriptor.h"
#include "midi_packet_queue.h"

#include <string.h>
#include "tusb.h"
#include "class/audio/audio.h"
#include "class/midi/midi.h"
#include "host/usbh_pvt.h"

#define MIDI_EP_BUFFER_SIZE 64u
#define MIDI_MAX_PACKETS_PER_TRANSFER (MIDI_EP_BUFFER_SIZE / 4u)

// PC->synth is produced on core 0 and consumed on the host core.
static midi_packet_queue_t to_host;
// Synth->PC is produced on the host core and consumed on core 0.
static midi_packet_queue_t to_device;

typedef struct {
    bool active;
    bool configured;
    bool in_busy;
    bool out_busy;
    bool in_waiting;
    uint8_t dev_addr;
    uint8_t interface_number;
    uint8_t endpoint_in;
    uint8_t endpoint_out;
    uint8_t input_cables;
    uint8_t output_cables;
    uint16_t endpoint_size;
    uint8_t rx_buffer[MIDI_EP_BUFFER_SIZE] __attribute__((aligned(4)));
    uint8_t tx_buffer[MIDI_EP_BUFFER_SIZE] __attribute__((aligned(4)));
    uint8_t tx_packet_count;
    uint32_t tx_start_tail;
} midi_host_context_t;

static midi_host_context_t context;
static volatile uint32_t published_info;
static volatile uint8_t published_endpoint_out;
static volatile bool published_active;
static volatile bool reset_pc_session_requested;

bool midi_host_send_packet(const uint8_t packet[4]) {
    if (!__atomic_load_n(&published_active, __ATOMIC_ACQUIRE)) return false;
    uint32_t info = __atomic_load_n(&published_info, __ATOMIC_RELAXED);
    uint8_t output_cables = (uint8_t)(info >> 8);
    if ((packet[0] >> 4) >= output_cables) return false;
    return midi_packet_queue_push(&to_host, packet);
}

bool midi_host_receive_packet(uint8_t packet[4]) {
    return midi_packet_queue_pop(&to_device, packet);
}

bool midi_host_send_ready(void) {
    return __atomic_load_n(&published_active, __ATOMIC_ACQUIRE) &&
           midi_packet_queue_count(&to_host) < MIDI_PACKET_QUEUE_CAPACITY;
}

void midi_host_discard_received(void) {
    midi_packet_queue_clear(&to_device);
}

void midi_host_reset_pc_session(void) {
    midi_host_discard_received();
    __atomic_store_n(&reset_pc_session_requested, true, __ATOMIC_RELEASE);
}

static bool midi_host_init(void) {
    memset(&context, 0, sizeof(context));
    midi_packet_queue_init(&to_host);
    midi_packet_queue_init(&to_device);
    __atomic_store_n(&published_active, false, __ATOMIC_RELEASE);
    return true;
}

static bool midi_host_deinit(void) {
    __atomic_store_n(&published_active, false, __ATOMIC_RELEASE);
    memset(&context, 0, sizeof(context));
    return true;
}

static bool midi_host_open(uint8_t rhport, uint8_t dev_addr,
                           const tusb_desc_interface_t *interface,
                           uint16_t max_len) {
    (void)rhport;
    if (interface->bInterfaceClass != TUSB_CLASS_AUDIO ||
        interface->bInterfaceSubClass != AUDIO_SUBCLASS_MIDI_STREAMING ||
        interface->bAlternateSetting != 0 || context.active) {
        return false;
    }

    uint16_t vid = 0;
    uint16_t pid = 0;
    (void)tuh_vid_pid_get(dev_addr, &vid, &pid);
    midi_host_interface_info_t parsed;
    if (!midi_host_parse_interface(vid, pid, (const uint8_t *)interface,
                                   max_len, &parsed)) {
        return false;
    }
    const uint8_t *raw_descriptors = (const uint8_t *)interface;
    const tusb_desc_endpoint_t *endpoint_in = (const tusb_desc_endpoint_t *)(
        const void *)(raw_descriptors + parsed.endpoint_in_offset);
    const tusb_desc_endpoint_t *endpoint_out = (const tusb_desc_endpoint_t *)(
        const void *)(raw_descriptors + parsed.endpoint_out_offset);
    if (!tuh_edpt_open(dev_addr, endpoint_in) || !tuh_edpt_open(dev_addr, endpoint_out)) {
        return false;
    }

    memset(&context, 0, sizeof(context));
    context.active = true;
    context.dev_addr = dev_addr;
    context.interface_number = parsed.interface_number;
    context.endpoint_in = parsed.endpoint_in;
    context.endpoint_out = parsed.endpoint_out;
    context.input_cables = parsed.input_cables;
    context.output_cables = parsed.output_cables;
    context.endpoint_size = parsed.endpoint_size_in;
    uint32_t info = ((uint32_t)context.interface_number << 24) |
                    ((uint32_t)parsed.input_cables << 16) |
                    ((uint32_t)parsed.output_cables << 8) |
                    context.endpoint_in;
    __atomic_store_n(&published_info, info, __ATOMIC_RELAXED);
    __atomic_store_n(&published_endpoint_out, context.endpoint_out, __ATOMIC_RELAXED);
    __atomic_store_n(&published_active, true, __ATOMIC_RELEASE);
    return true;
}

static bool start_input_transfer(void) {
    if (!context.active || !context.configured || context.in_busy ||
        context.endpoint_in == 0 ||
        MIDI_PACKET_QUEUE_CAPACITY - midi_packet_queue_count(&to_device) <
            MIDI_MAX_PACKETS_PER_TRANSFER) {
        context.in_waiting = true;
        return false;
    }

    if (!usbh_edpt_xfer(context.dev_addr, context.endpoint_in,
                        context.rx_buffer, context.endpoint_size)) {
        context.in_waiting = true;
        return false;
    }
    context.in_busy = true;
    context.in_waiting = false;
    return true;
}

static bool midi_host_set_config(uint8_t dev_addr, uint8_t interface_number) {
    if (context.active && context.dev_addr == dev_addr &&
        context.interface_number == interface_number) {
        context.configured = true;
        (void)start_input_transfer();
    }
    usbh_driver_set_config_complete(dev_addr, interface_number);
    return true;
}

static bool midi_host_xfer_cb(uint8_t dev_addr, uint8_t endpoint,
                              xfer_result_t result, uint32_t transferred) {
    if (!context.active || context.dev_addr != dev_addr) return false;

    if (endpoint == context.endpoint_in) {
        context.in_busy = false;
        if (result == XFER_RESULT_SUCCESS) {
            uint32_t complete_bytes = transferred & ~3u;
            for (uint32_t offset = 0; offset < complete_bytes; offset += 4) {
                if ((context.rx_buffer[offset] >> 4) >= context.input_cables) continue;
                if (!midi_packet_queue_push(&to_device, &context.rx_buffer[offset])) break;
            }
            (void)start_input_transfer();
        } else {
            context.in_waiting = true;
        }
        return true;
    }

    if (endpoint == context.endpoint_out) {
        context.out_busy = false;
        if (result == XFER_RESULT_SUCCESS) {
            (void)midi_packet_queue_consume_if_tail(
                &to_host, context.tx_start_tail, context.tx_packet_count);
        }
        context.tx_packet_count = 0;
        return true;
    }
    return false;
}

static void midi_host_close(uint8_t dev_addr) {
    if (context.active && context.dev_addr == dev_addr) {
        __atomic_store_n(&published_active, false, __ATOMIC_RELEASE);
        memset(&context, 0, sizeof(context));
        midi_packet_queue_clear(&to_host);
    }
}

usbh_class_driver_t const *usbh_app_driver_get_cb(uint8_t *driver_count) {
    static const usbh_class_driver_t driver = {
        .name = "USB MIDI Host",
        .init = midi_host_init,
        .deinit = midi_host_deinit,
        .open = midi_host_open,
        .set_config = midi_host_set_config,
        .xfer_cb = midi_host_xfer_cb,
        .close = midi_host_close,
    };
    *driver_count = 1;
    return &driver;
}

void midi_host_task(void) {
    if (__atomic_exchange_n(&reset_pc_session_requested, false, __ATOMIC_ACQ_REL)) {
        midi_packet_queue_clear(&to_host);
    }
    if (!context.active || !context.configured) return;

    if (context.in_waiting && !context.in_busy) (void)start_input_transfer();

    if (context.out_busy || context.endpoint_out == 0) return;
    uint32_t available = midi_packet_queue_count(&to_host);
    if (available == 0) return;

    uint32_t packets = available;
    if (packets > MIDI_MAX_PACKETS_PER_TRANSFER) packets = MIDI_MAX_PACKETS_PER_TRANSFER;
    uint32_t tail = __atomic_load_n(&to_host.tail, __ATOMIC_RELAXED);
    context.tx_start_tail = tail;
    for (uint32_t i = 0; i < packets; ++i) {
        memcpy(&context.tx_buffer[i * 4],
               to_host.packets[(tail + i) & (MIDI_PACKET_QUEUE_CAPACITY - 1u)], 4);
    }
    context.tx_packet_count = (uint8_t)packets;
    if (usbh_edpt_xfer(context.dev_addr, context.endpoint_out,
                       context.tx_buffer, (uint16_t)(packets * 4))) {
        context.out_busy = true;
    }
}

bool midi_host_get_info(uint8_t *interface_number, uint8_t *input_cables,
                        uint8_t *output_cables,
                        uint8_t *endpoint_in, uint8_t *endpoint_out) {
    if (!__atomic_load_n(&published_active, __ATOMIC_ACQUIRE)) return false;
    uint32_t info = __atomic_load_n(&published_info, __ATOMIC_RELAXED);
    if (interface_number) *interface_number = (uint8_t)(info >> 24);
    if (input_cables) *input_cables = (uint8_t)(info >> 16);
    if (output_cables) *output_cables = (uint8_t)(info >> 8);
    if (endpoint_in) *endpoint_in = (uint8_t)info;
    if (endpoint_out) *endpoint_out =
        __atomic_load_n(&published_endpoint_out, __ATOMIC_RELAXED);
    return true;
}
