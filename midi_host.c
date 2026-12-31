#include "midi_host.h"
#include "midi_host_descriptor.h"
#include "midi_packet_queue.h"
#include "midi_profiles.h"
#include "midi_route.h"
#include "midi_recovery.h"

#include <string.h>
#include "tusb.h"
#include "class/audio/audio.h"
#include "class/midi/midi.h"
#include "host/hcd.h"
#include "host/usbh_pvt.h"
#include "pio_usb_ll.h"

#define MIDI_EP_BUFFER_SIZE 64u
#define MIDI_MAX_PACKETS_PER_TRANSFER (MIDI_EP_BUFFER_SIZE / 4u)
#define MIDI_STALL_CLEAR_MAX_ATTEMPTS 3u
#define MIDI_STALL_PENDING_IN 0x01u
#define MIDI_STALL_PENDING_OUT 0x02u
#define PIO_USB_RHPORT_OFFSET 1u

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
    bool in_blocked;
    bool out_blocked;
    uint8_t dev_addr;
    uint8_t interface_number;
    uint8_t endpoint_in;
    uint8_t endpoint_out;
    tusb_desc_endpoint_t endpoint_desc_in;
    tusb_desc_endpoint_t endpoint_desc_out;
    uint8_t input_cables;
    uint8_t output_cables;
    uint16_t endpoint_size;
    uint8_t rx_buffer[MIDI_EP_BUFFER_SIZE] __attribute__((aligned(4)));
    uint8_t tx_buffer[MIDI_EP_BUFFER_SIZE] __attribute__((aligned(4)));
    uint8_t tx_packet_count;
    uint32_t tx_start_tail;
    uint8_t stall_pending;
    uint8_t stall_clear_endpoint;
    uint8_t stall_clear_attempts_in;
    uint8_t stall_clear_attempts_out;
    bool stall_clear_inflight;
} midi_host_context_t;

static midi_host_context_t context;
static uint32_t diag_interface_calls;
static uint32_t diag_midi_candidates;
static uint32_t diag_parse_failures;
static uint32_t diag_endpoint_open_failures;
static uint32_t diag_opened;
static uint32_t diag_last_interface;
static uint32_t diag_last_alternate;
static uint32_t diag_last_endpoint_count;
static uint32_t diag_last_descriptor_length;
static uint32_t diag_interface_word0[8];
static uint32_t diag_interface_word1[8];
static volatile uint32_t published_info;
static volatile uint8_t published_endpoint_out;
static volatile bool published_active;
static volatile bool reset_pc_session_requested;

static void midi_host_stall_clear_complete(tuh_xfer_t *transfer);

static bool midi_host_request_stall_clear(uint8_t endpoint) {
    tusb_control_request_t request = {0};
    request.bmRequestType_bit.direction = TUSB_DIR_OUT;
    request.bmRequestType_bit.type = TUSB_REQ_TYPE_STANDARD;
    request.bmRequestType_bit.recipient = TUSB_REQ_RCPT_ENDPOINT;
    request.bRequest = TUSB_REQ_CLEAR_FEATURE;
    request.wValue = TUSB_REQ_FEATURE_EDPT_HALT;
    request.wIndex = endpoint;

    tuh_xfer_t transfer = {
        .daddr = context.dev_addr,
        .ep_addr = 0,
        .setup = &request,
        .complete_cb = midi_host_stall_clear_complete,
        .user_data = endpoint,
    };
    if (!tuh_control_xfer(&transfer)) return false;
    context.stall_clear_endpoint = endpoint;
    context.stall_clear_inflight = true;
    return true;
}

static bool midi_host_reopen_endpoint(uint8_t dev_addr, uint8_t endpoint) {
    uint8_t rhport = usbh_get_rhport(dev_addr);
    if (rhport < PIO_USB_RHPORT_OFFSET) return false;
    const tusb_desc_endpoint_t *descriptor = endpoint == context.endpoint_in
        ? &context.endpoint_desc_in : &context.endpoint_desc_out;
    uint8_t pio_root = (uint8_t)(rhport - PIO_USB_RHPORT_OFFSET);
    if (!pio_usb_host_endpoint_close(pio_root, dev_addr, endpoint)) return false;
    return hcd_edpt_open(rhport, dev_addr, descriptor);
}

static void midi_host_stall_clear_complete(tuh_xfer_t *transfer) {
    uint8_t endpoint = (uint8_t)transfer->user_data;
    context.stall_clear_inflight = false;
    if (!context.active || transfer->daddr != context.dev_addr ||
        endpoint != context.stall_clear_endpoint) {
        return;
    }

    bool recovered = transfer->result == XFER_RESULT_SUCCESS &&
                     midi_host_reopen_endpoint(transfer->daddr, endpoint);
    uint8_t pending_bit = endpoint == context.endpoint_in
        ? MIDI_STALL_PENDING_IN : MIDI_STALL_PENDING_OUT;
    uint8_t *attempts = endpoint == context.endpoint_in
        ? &context.stall_clear_attempts_in : &context.stall_clear_attempts_out;
    if (recovered) {
        context.stall_pending &= (uint8_t)~pending_bit;
        *attempts = 0;
        if (endpoint == context.endpoint_in) {
            context.in_blocked = false;
            context.in_waiting = true;
        } else {
            context.out_blocked = false;
        }
    } else {
        ++(*attempts);
        if (!midi_recovery_should_retry_clear(*attempts, MIDI_STALL_CLEAR_MAX_ATTEMPTS)) {
            context.stall_pending &= (uint8_t)~pending_bit;
        }
    }
}

midi_route_result_t midi_host_send_packet(const uint8_t packet[4]) {
    bool active = __atomic_load_n(&published_active, __ATOMIC_ACQUIRE);
    uint32_t info = __atomic_load_n(&published_info, __ATOMIC_RELAXED);
    uint8_t output_cables = (uint8_t)(info >> 8);
    bool has_space = midi_packet_queue_count(&to_host) < MIDI_PACKET_QUEUE_CAPACITY;
    midi_route_result_t result = midi_route_decide(
        active, has_space, (uint8_t)(packet[0] >> 4), output_cables);
    if (result != MIDI_ROUTE_QUEUED) return result;
    return midi_packet_queue_push(&to_host, packet) ? MIDI_ROUTE_QUEUED : MIDI_ROUTE_RETRY;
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
    uint16_t vid = 0;
    uint16_t pid = 0;
    (void)tuh_vid_pid_get(dev_addr, &vid, &pid);
    midi_profile_cables_t profile = {0};
    bool fixed_profile = midi_profile_get_fixed_cables(
        vid, pid, interface->bInterfaceNumber, &profile);
    bool standard_midi_streaming = interface->bInterfaceClass == TUSB_CLASS_AUDIO &&
        interface->bInterfaceSubClass == AUDIO_SUBCLASS_MIDI_STREAMING;
    bool fixed_vendor_midi = fixed_profile && interface->bInterfaceClass == 0xffu &&
        interface->bInterfaceSubClass == 0xffu && interface->bInterfaceProtocol == 0u;

    uint32_t call_index = __atomic_fetch_add(&diag_interface_calls, 1u, __ATOMIC_RELAXED);
    if (call_index < 8u) {
        uint32_t word0 = (uint32_t)interface->bInterfaceNumber |
                         ((uint32_t)interface->bAlternateSetting << 8) |
                         ((uint32_t)interface->bInterfaceClass << 16) |
                         ((uint32_t)interface->bInterfaceSubClass << 24);
        uint32_t word1 = (uint32_t)interface->bInterfaceProtocol |
                         ((uint32_t)interface->bNumEndpoints << 8) |
                         ((uint32_t)max_len << 16);
        __atomic_store_n(&diag_interface_word0[call_index], word0, __ATOMIC_RELAXED);
        __atomic_store_n(&diag_interface_word1[call_index], word1, __ATOMIC_RELAXED);
    }
    if (standard_midi_streaming || fixed_vendor_midi) {
        __atomic_add_fetch(&diag_midi_candidates, 1u, __ATOMIC_RELAXED);
        __atomic_store_n(&diag_last_interface, interface->bInterfaceNumber, __ATOMIC_RELAXED);
        __atomic_store_n(&diag_last_alternate, interface->bAlternateSetting, __ATOMIC_RELAXED);
        __atomic_store_n(&diag_last_endpoint_count, interface->bNumEndpoints, __ATOMIC_RELAXED);
        __atomic_store_n(&diag_last_descriptor_length, max_len, __ATOMIC_RELAXED);
    }
    if ((!standard_midi_streaming && !fixed_vendor_midi) ||
        interface->bAlternateSetting != 0 || context.active) {
        return false;
    }

    midi_host_interface_info_t parsed;
    if (!midi_host_parse_interface(vid, pid, (const uint8_t *)interface,
                                   max_len, &parsed)) {
        __atomic_add_fetch(&diag_parse_failures, 1u, __ATOMIC_RELAXED);
        return false;
    }
    const uint8_t *raw_descriptors = (const uint8_t *)interface;
    const tusb_desc_endpoint_t *endpoint_in = (const tusb_desc_endpoint_t *)(
        const void *)(raw_descriptors + parsed.endpoint_in_offset);
    const tusb_desc_endpoint_t *endpoint_out = (const tusb_desc_endpoint_t *)(
        const void *)(raw_descriptors + parsed.endpoint_out_offset);
    if (!tuh_edpt_open(dev_addr, endpoint_in) || !tuh_edpt_open(dev_addr, endpoint_out)) {
        __atomic_add_fetch(&diag_endpoint_open_failures, 1u, __ATOMIC_RELAXED);
        return false;
    }

    memset(&context, 0, sizeof(context));
    context.active = true;
    context.dev_addr = dev_addr;
    context.interface_number = parsed.interface_number;
    context.endpoint_in = parsed.endpoint_in;
    context.endpoint_out = parsed.endpoint_out;
    context.endpoint_desc_in = *endpoint_in;
    context.endpoint_desc_out = *endpoint_out;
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
    __atomic_add_fetch(&diag_opened, 1u, __ATOMIC_RELAXED);
    return true;
}

static bool start_input_transfer(void) {
    if (!context.active || !context.configured || context.in_busy ||
        context.in_blocked || context.endpoint_in == 0 ||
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
        bool stalled = result == XFER_RESULT_STALLED;
        midi_recovery_action_t action = midi_recovery_decide(
            result == XFER_RESULT_SUCCESS, stalled, !stalled);
        if (action == MIDI_RECOVERY_COMPLETE) {
            uint32_t complete_bytes = transferred & ~3u;
            for (uint32_t offset = 0; offset < complete_bytes; offset += 4) {
                if ((context.rx_buffer[offset] >> 4) >= context.input_cables) continue;
                if (!midi_packet_queue_push(&to_device, &context.rx_buffer[offset])) break;
            }
            (void)start_input_transfer();
        } else if (action == MIDI_RECOVERY_RETRY) {
            context.in_waiting = true;
            (void)start_input_transfer();
        } else {
            context.in_waiting = false;
            context.in_blocked = true;
            context.stall_pending |= MIDI_STALL_PENDING_IN;
        }
        return true;
    }

    if (endpoint == context.endpoint_out) {
        context.out_busy = false;
        bool stalled = result == XFER_RESULT_STALLED;
        midi_recovery_action_t action = midi_recovery_decide(
            result == XFER_RESULT_SUCCESS, stalled, !stalled);
        if (action == MIDI_RECOVERY_COMPLETE) {
            (void)midi_packet_queue_consume_if_tail(
                &to_host, context.tx_start_tail, context.tx_packet_count);
        } else if (action == MIDI_RECOVERY_BLOCKED) {
            context.out_blocked = true;
            context.stall_pending |= MIDI_STALL_PENDING_OUT;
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

    if (context.stall_pending != 0u && !context.stall_clear_inflight) {
        uint8_t endpoint = (context.stall_pending & MIDI_STALL_PENDING_IN) != 0u
            ? context.endpoint_in : context.endpoint_out;
        (void)midi_host_request_stall_clear(endpoint);
    }

    if (context.in_waiting && !context.in_busy) (void)start_input_transfer();

    if (context.out_busy || context.out_blocked || context.endpoint_out == 0) return;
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

void midi_host_get_diagnostics(midi_host_diagnostics_t *diagnostics) {
    if (!diagnostics) return;
    diagnostics->interface_calls = __atomic_load_n(&diag_interface_calls, __ATOMIC_RELAXED);
    diagnostics->midi_candidates = __atomic_load_n(&diag_midi_candidates, __ATOMIC_RELAXED);
    diagnostics->parse_failures = __atomic_load_n(&diag_parse_failures, __ATOMIC_RELAXED);
    diagnostics->endpoint_open_failures =
        __atomic_load_n(&diag_endpoint_open_failures, __ATOMIC_RELAXED);
    diagnostics->opened = __atomic_load_n(&diag_opened, __ATOMIC_RELAXED);
    diagnostics->last_interface = __atomic_load_n(&diag_last_interface, __ATOMIC_RELAXED);
    diagnostics->last_alternate = __atomic_load_n(&diag_last_alternate, __ATOMIC_RELAXED);
    diagnostics->last_endpoint_count =
        __atomic_load_n(&diag_last_endpoint_count, __ATOMIC_RELAXED);
    diagnostics->last_descriptor_length =
        __atomic_load_n(&diag_last_descriptor_length, __ATOMIC_RELAXED);
    for (uint32_t i = 0; i < 8u; ++i) {
        uint32_t word0 = __atomic_load_n(&diag_interface_word0[i], __ATOMIC_RELAXED);
        uint32_t word1 = __atomic_load_n(&diag_interface_word1[i], __ATOMIC_RELAXED);
        diagnostics->interfaces[i].number = (uint8_t)word0;
        diagnostics->interfaces[i].alternate = (uint8_t)(word0 >> 8);
        diagnostics->interfaces[i].class_code = (uint8_t)(word0 >> 16);
        diagnostics->interfaces[i].subclass = (uint8_t)(word0 >> 24);
        diagnostics->interfaces[i].protocol = (uint8_t)word1;
        diagnostics->interfaces[i].endpoint_count = (uint8_t)(word1 >> 8);
        diagnostics->interfaces[i].descriptor_length = (uint16_t)(word1 >> 16);
    }
}
