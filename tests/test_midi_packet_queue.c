#include "midi_packet_queue.h"

#include <stdio.h>
#include <string.h>

static unsigned int checks;
static bool failed;

static void expect(bool condition, const char *message) {
    ++checks;
    if (!condition) {
        fprintf(stderr, "not ok %u: %s\n", checks, message);
        failed = true;
    } else {
        printf("ok %u: %s\n", checks, message);
    }
}

static void make_packet(uint32_t sequence, uint8_t packet[4]) {
    packet[0] = (uint8_t)(sequence & 0x0f);
    packet[1] = (uint8_t)sequence;
    packet[2] = (uint8_t)(sequence >> 8);
    packet[3] = (uint8_t)(sequence >> 16);
}

int main(void) {
    midi_packet_queue_t queue;
    midi_packet_queue_init(&queue);
    expect(midi_packet_queue_count(&queue) == 0, "new queue is empty");

    uint8_t packet[4];
    expect(!midi_packet_queue_pop(&queue, packet), "empty pop fails");

    for (uint32_t i = 0; i < MIDI_PACKET_QUEUE_CAPACITY; ++i) {
        make_packet(i, packet);
        expect(midi_packet_queue_push(&queue, packet), "push within capacity");
    }
    expect(midi_packet_queue_count(&queue) == MIDI_PACKET_QUEUE_CAPACITY,
           "queue reports full capacity");
    make_packet(999, packet);
    expect(!midi_packet_queue_push(&queue, packet), "full queue rejects without overwrite");

    for (uint32_t i = 0; i < MIDI_PACKET_QUEUE_CAPACITY; ++i) {
        uint8_t expected[4];
        make_packet(i, expected);
        expect(midi_packet_queue_pop(&queue, packet), "pop queued packet");
        expect(memcmp(packet, expected, sizeof packet) == 0, "FIFO order and bytes preserved");
    }

    for (uint32_t i = 0; i < 512; ++i) {
        uint8_t expected[4];
        make_packet(i + 1000, expected);
        expect(midi_packet_queue_push(&queue, expected), "push across ring wrap");
        expect(midi_packet_queue_pop(&queue, packet), "pop across ring wrap");
        expect(memcmp(packet, expected, sizeof packet) == 0, "packet survives ring wrap");
    }

    make_packet(2000, packet);
    expect(midi_packet_queue_push(&queue, packet), "push before clear");
    midi_packet_queue_clear(&queue);
    expect(midi_packet_queue_count(&queue) == 0, "clear discards queued packets");
    expect(!midi_packet_queue_pop(&queue, packet), "cleared queue cannot be popped");

    make_packet(3000, packet);
    expect(midi_packet_queue_push(&queue, packet), "push packet for in-flight transfer");
    uint32_t transfer_tail = __atomic_load_n(&queue.tail, __ATOMIC_ACQUIRE);
    midi_packet_queue_clear(&queue);
    make_packet(3001, packet);
    expect(midi_packet_queue_push(&queue, packet), "push new-session packet after clear");
    expect(!midi_packet_queue_consume_if_tail(&queue, transfer_tail, 1),
           "old transfer completion cannot consume new-session packet");
    expect(midi_packet_queue_pop(&queue, packet), "new-session packet remains queued");
    uint8_t expected[4];
    make_packet(3001, expected);
    expect(memcmp(packet, expected, sizeof packet) == 0,
           "new-session packet bytes are preserved");

    make_packet(3002, packet);
    expect(midi_packet_queue_push(&queue, packet), "push packet for successful completion");
    transfer_tail = __atomic_load_n(&queue.tail, __ATOMIC_ACQUIRE);
    expect(midi_packet_queue_consume_if_tail(&queue, transfer_tail, 1),
           "successful transfer consumes its original packet");
    expect(midi_packet_queue_count(&queue) == 0,
           "successful completion leaves no stale packet");

    return failed ? 1 : 0;
}
