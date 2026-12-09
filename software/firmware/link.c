#include "link.h"

/* Frame: preamble, start, type, sequence, length, payload, CRC, end. */
enum { PREAMBLE = 0x55, START = 0xD3, END = 0x7E };

static bool arrived(uint32_t now, uint32_t target)
{
    return (int32_t)(now - target) >= 0;
}

uint8_t link_crc8(const uint8_t *p, size_t n)
{
    uint8_t crc = 0;
    while (n--) {
        crc ^= *p++;
        for (unsigned i = 0; i < 8; ++i)
            crc = (uint8_t)((crc << 1) ^ ((crc & 0x80u) ? 0x07u : 0));
    }
    return crc;
}

uint8_t link_encode(const Frame *frame, uint8_t *wire)
{
    wire[0] = wire[1] = PREAMBLE;
    wire[2] = START;
    wire[3] = frame->type;
    wire[4] = frame->seq;
    wire[5] = frame->len;
    for (unsigned i = 0; i < frame->len; ++i)
        wire[6 + i] = frame->body[i];
    wire[6 + frame->len] = link_crc8(wire + 3, 3u + frame->len);
    wire[7 + frame->len] = END;
    return (uint8_t)(frame->len + 8u);
}

void link_init(Link *link, LinkIO io, uint32_t seed)
{
    *link = (Link){0};
    link->io = io;
    link->rng = seed ? seed : 0x773D2D43u;
}

static uint32_t next_random(Link *link)
{
    uint32_t value = link->rng;
    value ^= value << 13;
    value ^= value >> 17;
    value ^= value << 5;
    return link->rng = value;
}

bool link_submit(Link *link, const uint8_t *data, uint8_t len, uint32_t now)
{
    if (link->message != MESSAGE_IDLE || len == 0 || len > LINK_PAYLOAD_MAX)
        return false;
    if (!link->seeded_sequence) {
        link->sequence = (uint8_t)(next_random(link) ^ now ^ (now >> 8));
        link->seeded_sequence = true;
    }
    link->outgoing.type = FRAME_DATA;
    link->outgoing.seq = ++link->sequence;
    link->outgoing.len = len;
    for (unsigned i = 0; i < len; ++i)
        link->outgoing.body[i] = data[i];
    link->retries = 0;
    link->message = MESSAGE_READY;
    return true;
}

bool link_receiving(const Link *link)
{
    return link->tx == TX_NONE && !link->guard;
}

static void emit(Link *link, LinkEvent event, const Frame *frame, unsigned detail)
{
    link->io.event(link->io.context, event, frame, detail);
}

static bool same_frame(const Frame *a, const Frame *b)
{
    if (a->type != b->type || a->seq != b->seq || a->len != b->len)
        return false;
    for (unsigned i = 0; i < a->len; ++i)
        if (a->body[i] != b->body[i])
            return false;
    return true;
}

static void receive_frame(Link *link, const Frame *frame, uint32_t now)
{
    if (frame->type == FRAME_ACK) {
        if ((link->message == MESSAGE_WAIT_ACK || link->message == MESSAGE_BACKOFF) &&
            link->outgoing.seq == frame->seq) {
            link->message = MESSAGE_IDLE;
            emit(link, EVENT_ACK, &link->outgoing, link->retries);
        }
        return;
    }
    for (unsigned i = 0; i < frame->len; ++i)
        if (frame->body[i] < 0x20u || frame->body[i] > 0x7Eu) {
            emit(link, EVENT_BAD_FRAME, NULL, 0);
            return;
        }

    /* Acknowledge retries without showing the same message twice. */
    const bool duplicate = link->seen_delivery && now - link->last_delivery_at < LINK_DEDUP_MS &&
                           same_frame(&link->last_delivery, frame);
    link->ack_seq = frame->seq;
    link->ack_at = now + LINK_ACK_TURN_MS;
    link->ack_due = true;
    link->last_delivery_at = now;
    if (duplicate) {
        emit(link, EVENT_DUPLICATE, frame, 0);
        return;
    }
    link->last_delivery = *frame;
    link->seen_delivery = true;
    emit(link, EVENT_RX, frame, 0);
}

void link_input_error(Link *link)
{
    link->decoder.used = 0;
}

void link_input(Link *link, uint8_t byte, uint32_t now)
{
    if (!link_receiving(link))
        return;

    Decoder *d = &link->decoder;
    if (d->used && now - d->last_byte > LINK_RX_GAP_MS)
        d->used = 0;
    link->seen_rx = true;
    link->last_rx = d->last_byte = now;

    /* Lock on to two preamble bytes and the start marker. */
    if (d->used < 2) {
        d->used = byte == PREAMBLE ? (uint8_t)(d->used + 1u) : 0;
        return;
    }
    if (d->used == 2) {
        if (byte == START)
            ++d->used;
        else if (byte != PREAMBLE)
            d->used = 0;
        return;
    }

    d->bytes[d->used++] = byte;
    if (d->used == 6) {
        const uint8_t type = d->bytes[3], len = d->bytes[5];
        if ((type == FRAME_ACK && len == 0) ||
            (type == FRAME_DATA && len > 0 && len <= LINK_PAYLOAD_MAX))
            return;
        d->used = byte == PREAMBLE ? 1 : 0;
        emit(link, EVENT_BAD_FRAME, NULL, 0);
        return;
    }
    if (d->used < 8 || d->used != d->bytes[5] + 8u)
        return;

    const uint8_t len = d->bytes[5];
    d->used = byte == PREAMBLE ? 1 : 0;
    if (byte != END || d->bytes[6 + len] != link_crc8(d->bytes + 3, 3u + len)) {
        emit(link, EVENT_BAD_FRAME, NULL, 0);
        return;
    }
    Frame frame = {.type = d->bytes[3], .seq = d->bytes[4], .len = len};
    for (unsigned i = 0; i < len; ++i)
        frame.body[i] = d->bytes[6 + i];
    receive_frame(link, &frame, now);
}

static void transmit(Link *link, const Frame *frame, TxRole role)
{
    uint8_t wire[LINK_FRAME_MAX];
    const uint8_t count = link_encode(frame, wire);
    link->tx = role;
    link->decoder.used = 0;
    link->io.start(link->io.context, wire, count);
}

void link_tick(Link *link, uint32_t now)
{
    if (link->tx != TX_NONE) {
        if (link->io.busy(link->io.context))
            return;
        if (link->tx == TX_DATA) {
            link->message = MESSAGE_WAIT_ACK;
            link->deadline = now + LINK_ACK_TIMEOUT_MS;
        }
        /* Give the receiver time to recover after local transmission. */
        link->tx = TX_NONE;
        link->guard = true;
        link->guard_end = now + LINK_GUARD_MS;
    }
    if (link->guard) {
        if (!arrived(now, link->guard_end))
            return;
        link->guard = false;
    }

    if (link->ack_due) {
        if (arrived(now, link->ack_at)) {
            Frame ack = {.type = FRAME_ACK, .seq = link->ack_seq};
            link->ack_due = false;
            transmit(link, &ack, TX_ACK);
        }
        return;
    }

    if (link->message == MESSAGE_WAIT_ACK && arrived(now, link->deadline)) {
        if (link->retries == LINK_RETRIES) {
            link->message = MESSAGE_IDLE;
            emit(link, EVENT_FAILED, &link->outgoing, link->retries);
            return;
        }
        ++link->retries;
        link->message = MESSAGE_BACKOFF;
        link->deadline = now + 30u + next_random(link) % 180u;
        emit(link, EVENT_RETRY, &link->outgoing, link->retries);
    }

    if (link->message != MESSAGE_READY &&
        (link->message != MESSAGE_BACKOFF || !arrived(now, link->deadline)))
        return;
    if (link->seen_rx && now - link->last_rx < 30u)
        return;
    transmit(link, &link->outgoing, TX_DATA);
    emit(link, EVENT_SEND, &link->outgoing, link->retries);
}
