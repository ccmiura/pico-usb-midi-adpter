#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "hardware/i2c.h"
#include "pico/stdlib.h"

i2c_inst_t mock_i2c0;
static uint64_t now_ms;
static unsigned writes;
static unsigned init_baud;
static unsigned last_length;
static unsigned last_timeout;
static uint8_t display[8][128];

absolute_time_t make_timeout_time_ms(uint32_t delay_ms) {
    return now_ms + delay_ms;
}

bool time_reached(absolute_time_t time) {
    return now_ms >= time;
}

void gpio_set_function(unsigned pin, unsigned function) {
    (void)pin;
    (void)function;
}

void gpio_pull_up(unsigned pin) {
    (void)pin;
}

unsigned i2c_init(i2c_inst_t *i2c, unsigned baudrate) {
    (void)i2c;
    init_baud = baudrate;
    return baudrate;
}

int i2c_write_timeout_us(i2c_inst_t *i2c, uint8_t address,
                         const uint8_t *data, size_t length,
                         bool nostop, uint timeout_us) {
    (void)i2c;
    (void)nostop;
    assert(address == 0x3cu);
    ++writes;
    last_length = (unsigned)length;
    last_timeout = timeout_us;
    if (data[0] == 0x00) return (int)length;

    assert(length >= 7u);
    unsigned page = data[1] - 0xb0u;
    unsigned col = (data[3] & 0x0fu) | ((data[5] & 0x0fu) << 4u);
    assert(page < 8u && col + length - 7u <= 128u);
    memcpy(&display[page][col], &data[7], length - 7u);
    return (int)length;
}

#include "../oled.c"

int main(void) {
    oled_init();
    assert(init_baud == 100000u);
    assert(writes == 0u);

    now_ms = 100u;
    oled_task();
    assert(writes == 1u); // init command
    assert(oled_ready && startup_flush_pending);

    for (unsigned page = 0; page < 8u; ++page) {
        unsigned before = writes;
        oled_task();
        assert(writes == before + 1u);
        assert(last_length == 135u); // all 128 columns in one page write
        assert(last_timeout == OLED_TRANSFER_TIMEOUT_US * 8u);
        assert(startup_flush_page == page + 1u || !startup_flush_pending);
    }
    assert(!startup_flush_pending);
    assert(dirty_pages == 0u);
    assert(memcmp(display, frame, sizeof frame) == 0);

    oled_set_device(0x0582u, 0x0052u, true, true, 1u, 1u);
    while (screen_dirty || dirty_pages != 0u) oled_task();
    assert(strcmp(device_name(), "UM-1") == 0);
    assert(device_input_cables == 1u && device_output_cables == 1u);
    assert(memcmp(display, frame, sizeof frame) == 0);

    oled_midi_event(0u, false);
    assert(active[OLED_DIRECTION_OUTPUT][0]);
    assert(!active[OLED_DIRECTION_INPUT][0]);
    unsigned before_update = writes;
    oled_task();
    assert(last_length == OLED_CHUNK_SIZE + 7u);
    assert(last_length == 23u);
    assert(OLED_TRANSFER_TIMEOUT_US == 4000u);
    assert(last_timeout == OLED_TRANSFER_TIMEOUT_US);
    for (unsigned i = 1; i < 16u; ++i) oled_task();
    assert(writes == before_update + 16u); // two changed pages, eight chunks each
    assert(dirty_pages == 0u);
    assert(memcmp(display, frame, sizeof frame) == 0);

    oled_midi_event(0u, true);
    assert(active[OLED_DIRECTION_INPUT][0]);

    oled_set_device(0x0582u, 0x0003u, true, true, 3u, 6u);
    while (screen_dirty || dirty_pages != 0u) oled_task();
    assert(device_input_cables == 3u && device_output_cables == 6u);
    oled_midi_event(1u, true);
    assert(active[OLED_DIRECTION_INPUT][1]);
    oled_midi_event(0u, false);
    assert(active[OLED_DIRECTION_OUTPUT][0]);
    return 0;
}
