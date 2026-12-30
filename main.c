#include <stdio.h>
#include "hardware/clocks.h"
#include "midi_host.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"
#include "pio_usb.h"
#include "tusb.h"

enum { HOST_EVENT_NONE, HOST_EVENT_MOUNT, HOST_EVENT_UNMOUNT };

static volatile uint32_t host_event;
static volatile uint32_t host_vid;
static volatile uint32_t host_pid;
static uint8_t pending_host_packet[4];
static bool pending_host_packet_valid;
static uint8_t pending_device_packet[4];
static bool pending_device_packet_valid;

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

    tusb_rhport_init_t device_init = {
        .role = TUSB_ROLE_DEVICE,
        .speed = TUSB_SPEED_AUTO,
    };
    tusb_init(0, &device_init);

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
                pending_host_packet_valid = false;
            }
            if (!pending_device_packet_valid) {
                pending_device_packet_valid = midi_host_receive_packet(pending_device_packet);
            }
            if (pending_device_packet_valid &&
                tud_midi_n_packet_write(0, pending_device_packet)) {
                pending_device_packet_valid = false;
            }
        }

        uint32_t event = __atomic_exchange_n(&host_event, HOST_EVENT_NONE, __ATOMIC_ACQ_REL);
        if (event == HOST_EVENT_MOUNT) {
            char line[48];
            int length = snprintf(line, sizeof(line), "PIO-USB mounted %04lx:%04lx\r\n",
                                  (unsigned long)host_vid, (unsigned long)host_pid);
            if (length > 0 && tud_cdc_connected()) {
                (void)tud_cdc_write(line, (uint32_t)length);
            }
            uint8_t interface_number, input_cables, output_cables, endpoint_in, endpoint_out;
            if (midi_host_get_info(&interface_number, &input_cables, &output_cables,
                                   &endpoint_in, &endpoint_out)) {
                char midi_line[64];
                int midi_length = snprintf(midi_line, sizeof midi_line,
                    "MIDI if=%u cables=%u/%u IN=%02x OUT=%02x\r\n",
                    interface_number, input_cables, output_cables, endpoint_in, endpoint_out);
                if (midi_length > 0 && tud_cdc_connected()) {
                    (void)tud_cdc_write(midi_line, (uint32_t)midi_length);
                }
            } else if (tud_cdc_connected()) {
                static const char no_midi[] = "No USB-MIDI Streaming interface\r\n";
                (void)tud_cdc_write(no_midi, sizeof no_midi - 1);
            }
        } else if (event == HOST_EVENT_UNMOUNT) {
            pending_device_packet_valid = false;
            midi_host_discard_received();
            static const char line[] = "PIO-USB device removed\r\n";
            if (tud_cdc_connected()) (void)tud_cdc_write(line, sizeof(line) - 1);
        }

        if (tud_cdc_connected()) tud_cdc_write_flush();
    }
}

void tuh_mount_cb(uint8_t device_address) {
    uint16_t vid = 0;
    uint16_t pid = 0;
    (void)tuh_vid_pid_get(device_address, &vid, &pid);
    __atomic_store_n(&host_vid, vid, __ATOMIC_RELAXED);
    __atomic_store_n(&host_pid, pid, __ATOMIC_RELAXED);
    __atomic_store_n(&host_event, HOST_EVENT_MOUNT, __ATOMIC_RELEASE);
}

void tuh_umount_cb(uint8_t device_address) {
    (void)device_address;
    __atomic_store_n(&host_event, HOST_EVENT_UNMOUNT, __ATOMIC_RELEASE);
}

void tud_cdc_rx_cb(uint8_t interface_number) {
    (void)interface_number;
    uint8_t buffer[64];
    while (tud_cdc_available()) {
        uint32_t count = tud_cdc_read(buffer, sizeof(buffer));
        (void)tud_cdc_write(buffer, count);
    }
    tud_cdc_write_flush();
}

void tud_midi_rx_cb(uint8_t interface_number) {
    (void)interface_number;
}

void tud_umount_cb(void) {
    pending_host_packet_valid = false;
    pending_device_packet_valid = false;
    midi_host_reset_pc_session();
}
