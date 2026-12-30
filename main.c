#include <stdio.h>
#include "hardware/clocks.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"
#include "pio_usb.h"
#include "tusb.h"

enum { HOST_EVENT_NONE, HOST_EVENT_MOUNT, HOST_EVENT_UNMOUNT };

static volatile uint32_t host_event;
static volatile uint32_t host_vid;
static volatile uint32_t host_pid;

static void host_task(void) {
    sleep_ms(10);

    pio_usb_configuration_t configuration = PIO_USB_DEFAULT_CONFIG;
    configuration.pin_dp = 12;
    tuh_configure(1, TUH_CFGID_RPI_PIO_USB_CONFIGURATION, &configuration);
    tuh_init(1);

    for (;;) tuh_task();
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
        tud_task();

        uint32_t event = __atomic_exchange_n(&host_event, HOST_EVENT_NONE, __ATOMIC_ACQ_REL);
        if (event == HOST_EVENT_MOUNT) {
            char line[48];
            int length = snprintf(line, sizeof(line), "PIO-USB mounted %04lx:%04lx\r\n",
                                  (unsigned long)host_vid, (unsigned long)host_pid);
            if (length > 0 && tud_cdc_connected()) {
                (void)tud_cdc_write(line, (uint32_t)length);
            }
        } else if (event == HOST_EVENT_UNMOUNT) {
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
