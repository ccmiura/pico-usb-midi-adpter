#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#ifdef PICO_MIDI_ADAPTER_ENABLE_OLED
#include "oled.h"
#endif
#include "hardware/clocks.h"
#include "midi_host.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"
#include "pio_usb.h"
#include "host/hcd.h"
#include "midi_pc_profile.h"
#include "tusb.h"
#include "usb_descriptors.h"

enum { HOST_EVENT_NONE, HOST_EVENT_MOUNT, HOST_EVENT_UNMOUNT };

enum { DIAG_BUFFER_SIZE = 1024, HOST_EVENT_QUEUE_SIZE = 16 };

typedef struct {
    uint8_t type;
    uint16_t vid;
    uint16_t pid;
} host_event_t;

static host_event_t host_events[HOST_EVENT_QUEUE_SIZE];
static uint32_t host_event_head;
static uint32_t host_event_tail;
static uint32_t host_event_dropped;
static char diag_buffer[DIAG_BUFFER_SIZE];
static uint32_t diag_head;
static uint32_t diag_tail;
static uint32_t diag_dropped;
static uint32_t last_status_ms;
#ifdef PICO_MIDI_ADAPTER_ENABLE_OLED
static uint32_t last_oled_task_ms;
#endif
static uint32_t host_hcd_attach_count;
static uint32_t host_hcd_remove_count;
static uint32_t host_mount_count;
static uint32_t host_umount_count;
static bool host_mounted;
static uint16_t mounted_vid;
static uint16_t mounted_pid;
static uint8_t pending_host_packet[4];
static bool pending_host_packet_valid;
static uint8_t pending_device_packet[4];
static bool pending_device_packet_valid;
static bool pc_usb_connected;
static bool pc_usb_ever_connected;
static bool pc_usb_reconnect_pending;
static uint32_t pc_usb_reconnect_at;
static uint8_t pc_input_cables = 6u;
static uint32_t dropped_pc_input_cable_packets[16];

static void pc_usb_set_midi_profile(uint16_t vid, uint16_t pid,
                                    uint8_t downstream_input_cables,
                                    uint8_t downstream_output_cables) {
    uint8_t input_cables = 6u;
    uint8_t output_cables = 6u;
    if (!midi_pc_profile_get_cable_counts(vid, pid, downstream_input_cables,
                                          downstream_output_cables,
                                          &input_cables, &output_cables)) {
        vid = 0u;
        pid = 0u;
        input_cables = 6u;
        output_cables = 6u;
        downstream_input_cables = 6u;
        downstream_output_cables = 6u;
    }
    pc_input_cables = input_cables;
    bool descriptor_changed = usb_descriptors_set_midi_profile(
        vid, pid, downstream_input_cables, downstream_output_cables);
    if (!pc_usb_ever_connected) {
        (void)tud_connect();
        pc_usb_connected = true;
        pc_usb_ever_connected = true;
        return;
    }
    if (!descriptor_changed) return;

    if (pc_usb_connected) {
        (void)tud_disconnect();
        pc_usb_connected = false;
    }
    pc_usb_reconnect_pending = true;
    pc_usb_reconnect_at = to_ms_since_boot(get_absolute_time()) + 100u;
}

static void diag_log(const char *message, size_t length) {
    for (size_t i = 0; i < length; ++i) {
        uint32_t next = (diag_head + 1u) % DIAG_BUFFER_SIZE;
        if (next == diag_tail) {
            diag_tail = (diag_tail + 1u) % DIAG_BUFFER_SIZE;
            ++diag_dropped;
        }
        diag_buffer[diag_head] = message[i];
        diag_head = next;
    }
}

static void diag_printf(const char *format, ...) {
    char line[192];
    va_list args;
    va_start(args, format);
    int length = vsnprintf(line, sizeof line, format, args);
    va_end(args);
    if (length > 0) {
        size_t count = (size_t)length;
        if (count >= sizeof line) count = sizeof line - 1u;
        diag_log(line, count);
    }
}

static bool host_event_pop(host_event_t *event) {
    uint32_t tail = __atomic_load_n(&host_event_tail, __ATOMIC_RELAXED);
    uint32_t head = __atomic_load_n(&host_event_head, __ATOMIC_ACQUIRE);
    if (tail == head) return false;
    *event = host_events[tail & (HOST_EVENT_QUEUE_SIZE - 1u)];
    __atomic_store_n(&host_event_tail, tail + 1u, __ATOMIC_RELEASE);
    return true;
}

static void host_event_push(uint8_t type, uint16_t vid, uint16_t pid) {
    uint32_t head = __atomic_load_n(&host_event_head, __ATOMIC_RELAXED);
    uint32_t tail = __atomic_load_n(&host_event_tail, __ATOMIC_ACQUIRE);
    if (head - tail >= HOST_EVENT_QUEUE_SIZE) {
        __atomic_add_fetch(&host_event_dropped, 1u, __ATOMIC_RELAXED);
        return;
    }
    host_events[head & (HOST_EVENT_QUEUE_SIZE - 1u)] = (host_event_t){type, vid, pid};
    __atomic_store_n(&host_event_head, head + 1u, __ATOMIC_RELEASE);
}

static void diag_status(void) {
    uint8_t interface_number = 0, input_cables = 0, output_cables = 0;
    uint8_t endpoint_in = 0, endpoint_out = 0;
    midi_host_diagnostics_t host_diag;
    bool midi_open = midi_host_get_info(&interface_number, &input_cables,
                                        &output_cables, &endpoint_in, &endpoint_out);
    midi_host_get_diagnostics(&host_diag);
    uint32_t uptime = to_ms_since_boot(get_absolute_time()) / 1000u;
    diag_printf("status build=%s %s up=%lus cdc=%u host=%s mounted=%u hcd_attach=%lu hcd_remove=%lu mount=%lu umount=%lu",
                __DATE__, __TIME__, (unsigned long)uptime,
                tud_cdc_connected() ? 1u : 0u,
                midi_open ? "midi-open" : "none",
                host_mounted ? 1u : 0u,
                (unsigned long)__atomic_load_n(&host_hcd_attach_count, __ATOMIC_RELAXED),
                (unsigned long)__atomic_load_n(&host_hcd_remove_count, __ATOMIC_RELAXED),
                (unsigned long)__atomic_load_n(&host_mount_count, __ATOMIC_RELAXED),
                (unsigned long)__atomic_load_n(&host_umount_count, __ATOMIC_RELAXED));
    if (host_mounted) diag_printf(" usb=%04x:%04x", mounted_vid, mounted_pid);
    if (midi_open) {
        diag_printf(" if=%u cables=%u/%u IN=%02x OUT=%02x",
                    interface_number, input_cables, output_cables,
                    endpoint_in, endpoint_out);
    }
    diag_printf(" diag_drop=%lu event_drop=%lu\r\n",
                (unsigned long)diag_dropped,
                (unsigned long)__atomic_load_n(&host_event_dropped, __ATOMIC_RELAXED));
    diag_printf("midi_probe calls=%lu candidates=%lu parse_fail=%lu ep_fail=%lu opened=%lu",
                (unsigned long)host_diag.interface_calls,
                (unsigned long)host_diag.midi_candidates,
                (unsigned long)host_diag.parse_failures,
                (unsigned long)host_diag.endpoint_open_failures,
                (unsigned long)host_diag.opened);
    if (host_diag.midi_candidates != 0u) {
        diag_printf(" last=if%lu/alt%lu/eps%lu/len%lu",
                    (unsigned long)host_diag.last_interface,
                    (unsigned long)host_diag.last_alternate,
                    (unsigned long)host_diag.last_endpoint_count,
                    (unsigned long)host_diag.last_descriptor_length);
    }
    diag_log("\r\n", 2u);
    uint32_t observed = host_diag.interface_calls < 8u
        ? host_diag.interface_calls : 8u;
    for (uint32_t i = 0; i < observed; ++i) {
        const midi_host_interface_observation_t *itf = &host_diag.interfaces[i];
        diag_printf("midi_if%lu num=%u alt=%u class=%02x sub=%02x proto=%02x ep=%u len=%u\r\n",
                    (unsigned long)i, itf->number, itf->alternate,
                    itf->class_code, itf->subclass, itf->protocol,
                    itf->endpoint_count, itf->descriptor_length);
    }
}

static void diag_flush(void) {
    if (!tud_cdc_connected()) return;
    while (diag_tail != diag_head) {
        uint32_t contiguous = diag_head > diag_tail
            ? diag_head - diag_tail : DIAG_BUFFER_SIZE - diag_tail;
        uint32_t written = tud_cdc_write(&diag_buffer[diag_tail], contiguous);
        if (written == 0) break;
        diag_tail = (diag_tail + written) % DIAG_BUFFER_SIZE;
    }
    tud_cdc_write_flush();
}

static void host_task(void) {
    sleep_ms(10);

    pio_usb_configuration_t configuration = PIO_USB_DEFAULT_CONFIG;
    configuration.pin_dp = 12;
    tuh_configure(1, TUH_CFGID_RPI_PIO_USB_CONFIGURATION, &configuration);
    tuh_init(1);

    for (;;) {
        // Keep the router running even when TinyUSB has no host event queued.
        tuh_task_ext(0, false);
        midi_host_task();
    }
}

int main(void) {
    set_sys_clock_khz(120000, true);
    multicore_reset_core1();
    multicore_launch_core1(host_task);

    (void)usb_descriptors_set_midi_profile(0u, 0u, 6u, 6u);
    tusb_rhport_init_t device_init = {
        .role = TUSB_ROLE_DEVICE,
        .speed = TUSB_SPEED_AUTO,
    };
    tusb_init(0, &device_init);
    (void)tud_disconnect();
#ifdef PICO_MIDI_ADAPTER_ENABLE_OLED
    oled_init();
#endif

    for (;;) {
        // Route MIDI packets even while the device event queue is empty.
        tud_task_ext(0, false);

        if (tud_midi_n_mounted(0)) {
            for (;;) {
                if (!pending_host_packet_valid) {
                    if (!midi_host_send_ready() ||
                        !tud_midi_n_packet_read(0, pending_host_packet)) {
                        break;
                    }
                    pending_host_packet_valid = true;
                }

                midi_route_result_t result = midi_host_send_packet(pending_host_packet);
                if (result == MIDI_ROUTE_RETRY) break;
#ifdef PICO_MIDI_ADAPTER_ENABLE_OLED
                if (result == MIDI_ROUTE_QUEUED)
                    oled_midi_event(pending_host_packet[0] >> 4u, false);
#endif
                pending_host_packet_valid = false;
            }
            if (!pending_device_packet_valid) {
                pending_device_packet_valid = midi_host_receive_packet(pending_device_packet);
            }
            if (pending_device_packet_valid) {
                uint8_t downstream_cable = pending_device_packet[0] >> 4u;
                uint8_t pc_cable = 0u;
                bool mapped = midi_pc_profile_map_input_cable(
                    mounted_vid, mounted_pid, downstream_cable,
                    pc_input_cables, &pc_cable);
                if (!mapped) {
                    uint32_t count = ++dropped_pc_input_cable_packets[downstream_cable];
                    if (count == 1u || (count & 0xffu) == 0u) {
                        diag_printf("downstream IN cable=%u dropped count=%lu\r\n",
                                    (unsigned)downstream_cable,
                                    (unsigned long)count);
                    }
                    pending_device_packet_valid = false;
                } else {
                    uint8_t pc_packet[4];
                    memcpy(pc_packet, pending_device_packet, sizeof pc_packet);
                    pc_packet[0] = (uint8_t)((pc_packet[0] & 0x0fu) |
                                             (uint8_t)(pc_cable << 4u));
                    if (tud_midi_n_packet_write(0, pc_packet)) {
#ifdef PICO_MIDI_ADAPTER_ENABLE_OLED
                        oled_midi_event(pc_cable, true);
#endif
                        pending_device_packet_valid = false;
                    }
                }
            }
        }

        host_event_t event;
        while (host_event_pop(&event)) {
            if (event.type == HOST_EVENT_MOUNT) {
                host_mounted = true;
                mounted_vid = event.vid;
                mounted_pid = event.pid;
                memset(dropped_pc_input_cable_packets, 0,
                       sizeof dropped_pc_input_cable_packets);
                diag_printf("PIO-USB mounted %04x:%04x\r\n", mounted_vid, mounted_pid);
                uint8_t interface_number, input_cables, output_cables;
                uint8_t endpoint_in, endpoint_out;
                bool midi_open = midi_host_get_info(&interface_number, &input_cables,
                                                    &output_cables, &endpoint_in,
                                                    &endpoint_out);
                if (midi_open) {
                    pc_usb_set_midi_profile(mounted_vid, mounted_pid,
                                            input_cables, output_cables);
                } else {
                    pc_usb_set_midi_profile(0u, 0u, 6u, 6u);
                }
#ifdef PICO_MIDI_ADAPTER_ENABLE_OLED
                oled_set_device(mounted_vid, mounted_pid, true, midi_open,
                                midi_open ? pc_input_cables : 0u,
                                midi_open ? (mounted_vid == 0x0582u &&
                                    mounted_pid == 0x0003u ? 6u : output_cables) : 0u);
#endif
                if (midi_open) {
                    diag_printf("MIDI if=%u cables=%u/%u IN=%02x OUT=%02x\r\n",
                                interface_number, input_cables, output_cables,
                                endpoint_in, endpoint_out);
                } else {
                    diag_log("No USB-MIDI Streaming interface\r\n",
                             sizeof("No USB-MIDI Streaming interface\r\n") - 1u);
                }
            } else if (event.type == HOST_EVENT_UNMOUNT) {
                host_mounted = false;
                pending_device_packet_valid = false;
                midi_host_discard_received();
                pc_usb_set_midi_profile(0u, 0u, 6u, 6u);
#ifdef PICO_MIDI_ADAPTER_ENABLE_OLED
                oled_set_device(0, 0, false, false, 0u, 0u);
#endif
                diag_log("PIO-USB device removed\r\n",
                         sizeof("PIO-USB device removed\r\n") - 1u);
            }
        }

        uint32_t now = to_ms_since_boot(get_absolute_time());
        if (pc_usb_reconnect_pending && now >= pc_usb_reconnect_at) {
            (void)tud_connect();
            pc_usb_connected = true;
            pc_usb_reconnect_pending = false;
        }
#ifdef PICO_MIDI_ADAPTER_ENABLE_OLED
        if (now - last_oled_task_ms >= 10u) {
            last_oled_task_ms = now;
            oled_task();
        }
#endif
        if (now - last_status_ms >= 1000u) {
            last_status_ms = now;
            diag_status();
        }
        diag_flush();
    }
}

void tuh_mount_cb(uint8_t device_address) {
    uint16_t vid = 0;
    uint16_t pid = 0;
    (void)tuh_vid_pid_get(device_address, &vid, &pid);
    __atomic_add_fetch(&host_mount_count, 1u, __ATOMIC_RELAXED);
    host_event_push(HOST_EVENT_MOUNT, vid, pid);
}

void tuh_umount_cb(uint8_t device_address) {
    (void)device_address;
    __atomic_add_fetch(&host_umount_count, 1u, __ATOMIC_RELAXED);
    host_event_push(HOST_EVENT_UNMOUNT, 0, 0);
}

void tuh_event_hook_cb(uint8_t rhport, uint32_t eventid, bool in_isr) {
    (void)rhport;
    (void)in_isr;
    if (eventid == HCD_EVENT_DEVICE_ATTACH) {
        __atomic_add_fetch(&host_hcd_attach_count, 1u, __ATOMIC_RELAXED);
    } else if (eventid == HCD_EVENT_DEVICE_REMOVE) {
        __atomic_add_fetch(&host_hcd_remove_count, 1u, __ATOMIC_RELAXED);
    }
}

void tud_cdc_rx_cb(uint8_t interface_number) {
    (void)interface_number;
    uint8_t buffer[64];
    while (tud_cdc_available()) {
        uint32_t count = tud_cdc_read(buffer, sizeof(buffer));
        for (uint32_t i = 0; i < count; ++i) {
            if (buffer[i] == 's' || buffer[i] == 'S') diag_status();
        }
    }
}

void tud_midi_rx_cb(uint8_t interface_number) {
    (void)interface_number;
}

void tud_umount_cb(void) {
    pending_host_packet_valid = false;
    pending_device_packet_valid = false;
    midi_host_reset_pc_session();
}
