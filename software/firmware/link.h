#ifndef LIFI_LINK_H
#define LIFI_LINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    LINK_PAYLOAD_MAX = 64,
    LINK_FRAME_MAX = LINK_PAYLOAD_MAX + 8,
    LINK_BAUD = 600,
    LINK_CONSOLE_BAUD = 115200,
    LINK_GUARD_MS = 5,
    LINK_ACK_TURN_MS = 16,
    LINK_ACK_TIMEOUT_MS = 320,
    LINK_RETRIES = 3,
    LINK_RX_GAP_MS = 60,
    LINK_DEDUP_MS = 6000
};

enum { FRAME_DATA = 1, FRAME_ACK = 2 };
typedef enum {
    EVENT_SEND, EVENT_RX, EVENT_ACK, EVENT_RETRY, EVENT_FAILED,
    EVENT_BAD_FRAME, EVENT_DUPLICATE
} LinkEvent;

typedef struct {
    uint8_t type, seq, len;
    uint8_t body[LINK_PAYLOAD_MAX];
} Frame;

typedef struct {
    uint8_t bytes[LINK_FRAME_MAX];
    uint8_t used;
    uint32_t last_byte;
} Decoder;

typedef struct {
    void (*start)(void *context, const uint8_t *wire, uint8_t count);
    bool (*busy)(void *context);
    void (*event)(void *context, LinkEvent event, const Frame *frame, unsigned detail);
    void *context;
} LinkIO;

typedef enum { MESSAGE_IDLE, MESSAGE_READY, MESSAGE_WAIT_ACK, MESSAGE_BACKOFF } MessageState;
typedef enum { TX_NONE, TX_DATA, TX_ACK } TxRole;

typedef struct {
    LinkIO io;
    Frame outgoing;
    Frame last_delivery;
    Decoder decoder;
    uint32_t rng, deadline, last_rx, last_delivery_at, guard_end, ack_at;
    uint8_t sequence, retries, ack_seq;
    bool seen_rx, seen_delivery, guard, ack_due, seeded_sequence;
    MessageState message;
    TxRole tx;
} Link;

uint8_t link_crc8(const uint8_t *p, size_t n);
uint8_t link_encode(const Frame *frame, uint8_t *wire);
void link_init(Link *link, LinkIO io, uint32_t seed);
bool link_submit(Link *link, const uint8_t *data, uint8_t len, uint32_t now);
void link_input(Link *link, uint8_t byte, uint32_t now);
void link_input_error(Link *link);
void link_tick(Link *link, uint32_t now);
bool link_receiving(const Link *link);
#endif
