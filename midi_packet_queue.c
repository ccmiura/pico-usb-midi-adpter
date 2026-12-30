#include "midi_packet_queue.h"

#include <string.h>

#define MIDI_PACKET_QUEUE_MASK (MIDI_PACKET_QUEUE_CAPACITY - 1u)

_Static_assert((MIDI_PACKET_QUEUE_CAPACITY & MIDI_PACKET_QUEUE_MASK) == 0,
               "MIDI queue size must be a power of two");

void midi_packet_queue_init(midi_packet_queue_t *queue) {
    __atomic_store_n(&queue->head, 0, __ATOMIC_RELAXED);
    __atomic_store_n(&queue->tail, 0, __ATOMIC_RELAXED);
}

uint32_t midi_packet_queue_count(const midi_packet_queue_t *queue) {
    uint32_t head = __atomic_load_n(&queue->head, __ATOMIC_ACQUIRE);
    uint32_t tail = __atomic_load_n(&queue->tail, __ATOMIC_ACQUIRE);
    return head - tail;
}

bool midi_packet_queue_push(midi_packet_queue_t *queue, const uint8_t packet[4]) {
    uint32_t head = __atomic_load_n(&queue->head, __ATOMIC_RELAXED);
    uint32_t tail = __atomic_load_n(&queue->tail, __ATOMIC_ACQUIRE);
    if (head - tail >= MIDI_PACKET_QUEUE_CAPACITY) return false;

    memcpy(queue->packets[head & MIDI_PACKET_QUEUE_MASK], packet, 4);
    __atomic_store_n(&queue->head, head + 1u, __ATOMIC_RELEASE);
    return true;
}

bool midi_packet_queue_pop(midi_packet_queue_t *queue, uint8_t packet[4]) {
    uint32_t tail = __atomic_load_n(&queue->tail, __ATOMIC_RELAXED);
    uint32_t head = __atomic_load_n(&queue->head, __ATOMIC_ACQUIRE);
    if (tail == head) return false;

    memcpy(packet, queue->packets[tail & MIDI_PACKET_QUEUE_MASK], 4);
    __atomic_store_n(&queue->tail, tail + 1u, __ATOMIC_RELEASE);
    return true;
}

bool midi_packet_queue_consume_if_tail(midi_packet_queue_t *queue,
                                       uint32_t expected_tail,
                                       uint32_t packet_count) {
    uint32_t head = __atomic_load_n(&queue->head, __ATOMIC_ACQUIRE);
    if (head - expected_tail < packet_count) return false;
    return __atomic_compare_exchange_n(&queue->tail, &expected_tail,
                                       expected_tail + packet_count, false,
                                       __ATOMIC_RELEASE, __ATOMIC_RELAXED);
}

void midi_packet_queue_clear(midi_packet_queue_t *queue) {
    uint32_t head = __atomic_load_n(&queue->head, __ATOMIC_ACQUIRE);
    __atomic_store_n(&queue->tail, head, __ATOMIC_RELEASE);
}
