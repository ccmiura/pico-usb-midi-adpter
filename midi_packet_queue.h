#pragma once

#include <stdbool.h>
#include <stdint.h>

#define MIDI_PACKET_QUEUE_CAPACITY 128u

typedef struct {
    uint8_t packets[MIDI_PACKET_QUEUE_CAPACITY][4];
    volatile uint32_t head;
    volatile uint32_t tail;
} midi_packet_queue_t;

void midi_packet_queue_init(midi_packet_queue_t *queue);
uint32_t midi_packet_queue_count(const midi_packet_queue_t *queue);
bool midi_packet_queue_push(midi_packet_queue_t *queue, const uint8_t packet[4]);
bool midi_packet_queue_pop(midi_packet_queue_t *queue, uint8_t packet[4]);
bool midi_packet_queue_consume_if_tail(midi_packet_queue_t *queue,
                                       uint32_t expected_tail,
                                       uint32_t packet_count);
void midi_packet_queue_clear(midi_packet_queue_t *queue);
