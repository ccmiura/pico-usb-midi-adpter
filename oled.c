#include "oled.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "hardware/i2c.h"
#include "pico/stdlib.h"

enum {
    OLED_WIDTH = 128,
    OLED_HEIGHT = 64,
    OLED_PAGES = OLED_HEIGHT / 8,
    OLED_FRAME_SIZE = OLED_WIDTH * OLED_PAGES,
    OLED_CHUNK_SIZE = 16,
    OLED_INIT_TIMEOUT_US = 4000,
    OLED_TRANSFER_TIMEOUT_US = 4000,
    OLED_MAX_TRANSFER_FAILURES = 3,
};

static uint8_t frame[OLED_FRAME_SIZE];
static uint8_t displayed[OLED_FRAME_SIZE];
enum { OLED_DIRECTION_INPUT, OLED_DIRECTION_OUTPUT, OLED_DIRECTION_COUNT };
static absolute_time_t active_until[OLED_DIRECTION_COUNT][6];
static bool active[OLED_DIRECTION_COUNT][6];
static bool shown[OLED_DIRECTION_COUNT][6];
static bool oled_ready;
static bool init_pending;
static uint8_t init_attempts;
static absolute_time_t next_init_attempt;
static uint8_t consecutive_transfer_failures;
static uint8_t dirty_pages;
static bool page_transfer_active;
static uint8_t flush_page;
static uint8_t flush_col;
static bool startup_flush_pending;
static uint8_t startup_flush_page;
static bool device_mounted;
static bool device_midi_open;
static bool screen_dirty;
static uint16_t device_vid;
static uint16_t device_pid;
static uint8_t device_input_cables;
static uint8_t device_output_cables;

// 5x7 glyphs used by the status and port labels.
static const uint8_t font[95][5] = {
    ['0' - 32] = {0x3e,0x51,0x49,0x45,0x3e},
    ['2' - 32] = {0x62,0x51,0x49,0x49,0x46},
    ['3' - 32] = {0x22,0x49,0x49,0x49,0x36},
    ['4' - 32] = {0x18,0x14,0x12,0x7f,0x10},
    ['5' - 32] = {0x2f,0x49,0x49,0x49,0x31},
    ['6' - 32] = {0x3e,0x49,0x49,0x49,0x32},
    ['7' - 32] = {0x01,0x71,0x09,0x05,0x03},
    ['8' - 32] = {0x36,0x49,0x49,0x49,0x36},
    ['9' - 32] = {0x26,0x49,0x49,0x49,0x3e},
    ['-' - 32] = {0x08,0x08,0x08,0x08,0x08},
    ['A' - 32] = {0x7e,0x11,0x11,0x11,0x7e},
    ['B' - 32] = {0x7f,0x49,0x49,0x49,0x36},
    ['C' - 32] = {0x3e,0x41,0x41,0x41,0x22},
    ['D' - 32] = {0x7f,0x41,0x41,0x22,0x1c},
    ['E' - 32] = {0x7f,0x49,0x49,0x49,0x41},
    ['F' - 32] = {0x7f,0x09,0x09,0x09,0x01},
    ['I' - 32] = {0x00,0x41,0x7f,0x41,0x00},
    ['M' - 32] = {0x7f,0x02,0x0c,0x02,0x7f},
    ['N' - 32] = {0x7f,0x04,0x08,0x10,0x7f},
    ['O' - 32] = {0x3e,0x41,0x41,0x41,0x3e},
    ['P' - 32] = {0x7f,0x09,0x09,0x09,0x06},
    ['R' - 32] = {0x7f,0x09,0x19,0x29,0x46},
    ['S' - 32] = {0x26,0x49,0x49,0x49,0x32},
    ['T' - 32] = {0x01,0x01,0x7f,0x01,0x01},
    ['U' - 32] = {0x3f,0x40,0x40,0x40,0x3f},
    ['V' - 32] = {0x1f,0x20,0x40,0x20,0x1f},
    ['W' - 32] = {0x7f,0x20,0x18,0x20,0x7f},
    ['Y' - 32] = {0x03,0x04,0x78,0x04,0x03},
    ['1' - 32] = {0x00,0x42,0x7f,0x40,0x00},
};

static bool write_bytes(const uint8_t *bytes, size_t count, uint timeout_us) {
    return i2c_write_timeout_us(OLED_I2C_PORT, OLED_I2C_ADDRESS, bytes, count,
                                false, timeout_us) == (int)count;
}

static void pixel(unsigned x, unsigned y, bool on) {
    if (x >= OLED_WIDTH || y >= OLED_HEIGHT) return;
    size_t index = (size_t)(y / 8u) * OLED_WIDTH + x;
    uint8_t mask = (uint8_t)(1u << (y & 7u));
    if (on) frame[index] |= mask;
    else frame[index] &= (uint8_t)~mask;
}

static unsigned text_width(const char *text) {
    size_t chars = strlen(text);
    return chars == 0 ? 0 : (unsigned)(chars * 6u - 1u);
}

static void draw_text(unsigned x, unsigned y, const char *text, bool invert) {
    while (*text) {
        char ch = *text++;
        if (ch >= 32 && ch <= 126) {
            const uint8_t *glyph = font[(unsigned char)ch - 32u];
            for (unsigned col = 0; col < 5; ++col) {
                for (unsigned row = 0; row < 7; ++row) {
                    bool ink = ((glyph[col] >> row) & 1u) != 0;
                    pixel(x + col, y + row, ink != invert);
                }
            }
        }
        x += 6u;
    }
}

static void center_text(unsigned y, const char *text) {
    unsigned width = text_width(text);
    draw_text(width < OLED_WIDTH ? (OLED_WIDTH - width) / 2u : 0u, y, text, false);
}

static const char *device_name(void) {
    if (!device_mounted) return "NO DEVICE";
    if (device_vid == 0x0582u && device_pid == 0x0003u) return "SC-8850";
    if (device_vid == 0x0582u &&
        (device_pid == 0x0009u || device_pid == 0x0052u)) return "UM-1";
    return "USB DEVICE";
}

static const char *device_status(void) {
    if (!device_mounted) return "WAIT USB";
    return device_midi_open ? "MIDI READY" : "USB FOUND";
}

static void draw_port(unsigned port, unsigned direction, bool lit) {
    static const char *const sc8850_output_labels[6] = {
        "PA", "PB", "PC", "PD", "01", "02",
    };
    char number_label[3] = {
        direction == OLED_DIRECTION_INPUT ? 'I' : 'O',
        (char)('1' + port),
        '\0',
    };
    const char *label = number_label;
    if (device_vid == 0x0582u && device_pid == 0x0003u &&
        direction == OLED_DIRECTION_OUTPUT && port < 6u) {
        label = sc8850_output_labels[port];
    }
    unsigned x = 4u + port * 20u;
    unsigned y = direction == OLED_DIRECTION_INPUT ? 38u : 51u;
    for (unsigned yy = 0; yy < 11u; ++yy) {
        for (unsigned xx = 0; xx < 18u; ++xx) {
            bool border = yy == 0u || yy == 10u || xx == 0u || xx == 17u;
            pixel(x + xx, y + yy, lit || border);
        }
    }
    unsigned label_width = text_width(label);
    draw_text(x + (18u - label_width) / 2u, y + 2u, label, lit);
}

static void draw_screen(void) {
    memset(frame, 0, sizeof frame);
    center_text(5, device_name());
    center_text(18, device_status());
    char ports[24];
    if (!device_midi_open) {
        memcpy(ports, "NO MIDI", sizeof "NO MIDI");
    } else if (device_input_cables == 0u) {
        (void)snprintf(ports, sizeof ports, "OUT %u", device_output_cables);
    } else if (device_output_cables == 0u) {
        (void)snprintf(ports, sizeof ports, "IN %u", device_input_cables);
    } else {
        (void)snprintf(ports, sizeof ports, "IN %u OUT %u",
                       device_input_cables, device_output_cables);
    }
    center_text(29, ports);
    for (unsigned direction = 0; direction < OLED_DIRECTION_COUNT; ++direction) {
        unsigned direction_count = direction == OLED_DIRECTION_INPUT
            ? device_input_cables : device_output_cables;
        for (unsigned port = 0; port < 6u; ++port) {
            bool lit = port < direction_count && active[direction][port] &&
                       !time_reached(active_until[direction][port]);
            shown[direction][port] = lit;
            if (port < direction_count) draw_port(port, direction, lit);
        }
    }
    dirty_pages = 0xffu;
    page_transfer_active = false;
}

static bool page_matches_frame(uint8_t page) {
    size_t offset = (size_t)page * OLED_WIDTH;
    return memcmp(&frame[offset], &displayed[offset], OLED_WIDTH) == 0;
}

static bool write_page(uint8_t page, uint8_t col, const uint8_t *data,
                       unsigned count, uint timeout_us) {
    uint8_t packet[OLED_WIDTH + 7u];
    packet[0] = 0x80;
    packet[1] = (uint8_t)(0xb0u + page);
    packet[2] = 0x80;
    packet[3] = (uint8_t)(col & 0x0fu);
    packet[4] = 0x80;
    packet[5] = (uint8_t)(0x10u | (col >> 4u));
    packet[6] = 0x40;
    memcpy(&packet[7], data, count);
    return write_bytes(packet, count + 7u, timeout_us);
}

static void refresh_activity(void) {
    for (unsigned direction = 0; direction < OLED_DIRECTION_COUNT; ++direction) {
        unsigned direction_count = direction == OLED_DIRECTION_INPUT
            ? device_input_cables : device_output_cables;
        for (unsigned port = 0; port < direction_count; ++port) {
            bool lit = active[direction][port] &&
                       !time_reached(active_until[direction][port]);
            if (active[direction][port] && !lit)
                active[direction][port] = false;
            if (lit == shown[direction][port]) continue;
            shown[direction][port] = lit;
            draw_port(port, direction, lit);
            unsigned y = direction == OLED_DIRECTION_INPUT ? 38u : 51u;
            unsigned first = y / 8u;
            unsigned last = (y + 10u) / 8u;
            for (unsigned page = first; page <= last; ++page)
                dirty_pages |= (uint8_t)(1u << page);
        }
    }
}

void oled_init(void) {
    oled_ready = false;
    init_pending = true;
    init_attempts = 0;
    consecutive_transfer_failures = 0;
    page_transfer_active = false;
    flush_page = 0;
    flush_col = 0;
    dirty_pages = 0;
    startup_flush_pending = false;
    startup_flush_page = 0;
    memset(displayed, 0, sizeof displayed);

    i2c_init(OLED_I2C_PORT, OLED_I2C_BAUDRATE);
    gpio_set_function(OLED_SDA_PIN, GPIO_FUNC_I2C);
    gpio_set_function(OLED_SCL_PIN, GPIO_FUNC_I2C);
    gpio_pull_up(OLED_SDA_PIN);
    gpio_pull_up(OLED_SCL_PIN);
    next_init_attempt = make_timeout_time_ms(100);
}

void oled_set_device(uint16_t vid, uint16_t pid, bool mounted, bool midi_open,
                     uint8_t input_cables, uint8_t output_cables) {
    if (device_vid == vid && device_pid == pid && device_mounted == mounted &&
        device_midi_open == midi_open && device_input_cables == input_cables &&
        device_output_cables == output_cables) return;
    memset(active, 0, sizeof active);
    memset(shown, 0, sizeof shown);
    device_vid = vid;
    device_pid = pid;
    device_mounted = mounted;
    device_midi_open = midi_open;
    device_input_cables = input_cables;
    device_output_cables = output_cables;
    screen_dirty = true;
}

void oled_midi_event(unsigned port, bool input_direction) {
    unsigned direction = input_direction
        ? OLED_DIRECTION_INPUT : OLED_DIRECTION_OUTPUT;
    unsigned direction_count = input_direction
        ? device_input_cables : device_output_cables;
    if (port >= direction_count || port >= 6u) return;
    active_until[direction][port] = make_timeout_time_ms(500);
    active[direction][port] = true;
}

void oled_task(void) {
    if (!oled_ready) {
        if (!init_pending || !time_reached(next_init_attempt)) return;
        static const uint8_t commands[] = {
            0xae, 0xd5, 0x80, 0xa8, 0x3f, 0xd3, 0x00, 0x40,
            0x8d, 0x14, 0x20, 0x02, 0xa1, 0xc8, 0xda, 0x12,
            0x81, 0x7f, 0xd9, 0xf1, 0xdb, 0x40, 0xa4, 0xa6, 0xaf
        };
        uint8_t packet[sizeof commands + 1u];
        packet[0] = 0x00;
        memcpy(&packet[1], commands, sizeof commands);
        if (!write_bytes(packet, sizeof packet, OLED_INIT_TIMEOUT_US)) {
            if (++init_attempts >= 2u) {
                init_pending = false;
                return;
            }
            next_init_attempt = make_timeout_time_ms(10);
            return;
        }
        init_pending = false;
        oled_ready = true;
        draw_screen();
        startup_flush_pending = true;
        startup_flush_page = 0;
        return;
    }

    if (screen_dirty) {
        screen_dirty = false;
        draw_screen();
        if (startup_flush_pending) startup_flush_page = 0;
    } else {
        refresh_activity();
    }

    if (startup_flush_pending) {
        if (!write_page(startup_flush_page, 0,
                        &frame[(size_t)startup_flush_page * OLED_WIDTH], OLED_WIDTH,
                        OLED_TRANSFER_TIMEOUT_US * 8u)) {
            if (++consecutive_transfer_failures >= OLED_MAX_TRANSFER_FAILURES)
                oled_ready = false;
            return;
        }
        consecutive_transfer_failures = 0;
        memcpy(&displayed[(size_t)startup_flush_page * OLED_WIDTH],
               &frame[(size_t)startup_flush_page * OLED_WIDTH], OLED_WIDTH);
        dirty_pages &= (uint8_t)~(1u << startup_flush_page);
        if (++startup_flush_page >= OLED_PAGES) {
            startup_flush_pending = false;
            page_transfer_active = false;
        }
        return;
    }

    if (!dirty_pages) {
        page_transfer_active = false;
        return;
    }
    if (!page_transfer_active || !(dirty_pages & (1u << flush_page))) {
        for (flush_page = 0; flush_page < OLED_PAGES; ++flush_page)
            if (dirty_pages & (1u << flush_page)) break;
        flush_col = 0;
        page_transfer_active = true;
    }

    unsigned count = OLED_WIDTH - flush_col;
    if (count > OLED_CHUNK_SIZE) count = OLED_CHUNK_SIZE;
    if (!write_page(flush_page, flush_col,
                    &frame[(size_t)flush_page * OLED_WIDTH + flush_col], count,
                    OLED_TRANSFER_TIMEOUT_US)) {
        if (++consecutive_transfer_failures >= OLED_MAX_TRANSFER_FAILURES)
            oled_ready = false;
        return;
    }

    consecutive_transfer_failures = 0;
    memcpy(&displayed[(size_t)flush_page * OLED_WIDTH + flush_col],
           &frame[(size_t)flush_page * OLED_WIDTH + flush_col], count);
    flush_col = (uint8_t)(flush_col + count);
    if (flush_col >= OLED_WIDTH) {
        if (page_matches_frame(flush_page))
            dirty_pages &= (uint8_t)~(1u << flush_page);
        page_transfer_active = false;
        flush_col = 0;
    }
}
