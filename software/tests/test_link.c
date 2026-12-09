#include "link.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct Sim Sim;
typedef struct {
    Link link;
    Sim *sim;
    unsigned peer;
    uint8_t tx[LINK_FRAME_MAX], sent, size, drop_ack, corrupt_data;
    uint32_t tx_start;
    unsigned sends, rx, ack, retry, fail, bad, dup;
    Frame delivered;
} Node;

struct Sim {
    Node nodes[2];
    uint32_t now;
    bool blocked, collided;
};

static void start(void *context, const uint8_t *wire, uint8_t count)
{
    Node *n = context;
    assert(n->size == 0);
    memcpy(n->tx, wire, count);
    n->tx_start = n->sim->now;
    n->sent = 0;
    n->size = count;
    if (n->tx[3] != FRAME_ACK && n->corrupt_data) {
        n->tx[6] ^= 4;
        --n->corrupt_data;
    }
}

static bool busy(void *context)
{
    return ((Node *)context)->size != 0;
}

static void event(void *context, LinkEvent what, const Frame *frame, unsigned detail)
{
    (void)detail;
    Node *n = context;
    switch (what) {
    case EVENT_SEND: ++n->sends; break;
    case EVENT_RX: ++n->rx; n->delivered = *frame; break;
    case EVENT_ACK: ++n->ack; break;
    case EVENT_RETRY: ++n->retry; break;
    case EVENT_FAILED: ++n->fail; break;
    case EVENT_BAD_FRAME: ++n->bad; break;
    case EVENT_DUPLICATE: ++n->dup; break;
    }
}

static void initialize(Sim *s, uint32_t start_time)
{
    memset(s, 0, sizeof(*s));
    s->now = start_time;
    for (unsigned i = 0; i < 2; ++i) {
        Node *n = &s->nodes[i];
        n->sim = s;
        n->peer = 1u - i;
        link_init(&n->link, (LinkIO){start, busy, event, n}, 0x13531u + i * 0x324232u);
    }
}

static void send(Sim *s, unsigned from, const char *text)
{
    assert(link_submit(&s->nodes[from].link, (const uint8_t *)text,
                       (uint8_t)strlen(text), s->now));
}

static void run(Sim *s, unsigned ms)
{
    for (unsigned moment = 0; moment < ms; ++moment, ++s->now) {
        if (s->nodes[0].size && s->nodes[1].size)
            s->collided = true;
        for (unsigned i = 0; i < 2; ++i) {
            Node *n = &s->nodes[i], *p = &s->nodes[n->peer];
            if (!n->size || s->now - n->tx_start < ((n->sent + 1u) * 10000u + 599u) / 600u)
                continue;
            const bool lossy = n->tx[3] == FRAME_ACK && n->drop_ack;
            if (!lossy && !s->blocked && !s->collided)
                link_input(&p->link, n->tx[n->sent], s->now);
            if (++n->sent == n->size) {
                if (lossy)
                    --n->drop_ack;
                n->size = 0;
            }
        }
        if (!s->nodes[0].size && !s->nodes[1].size)
            s->collided = false;
        for (unsigned i = 0; i < 2; ++i)
            link_tick(&s->nodes[i].link, s->now);
    }
}

int main(void)
{
    Sim s;
    assert(link_crc8((const uint8_t *)"123456789", 9) == 0xf4);
    initialize(&s, 0);
    Node *a = &s.nodes[0], *b = &s.nodes[1];
    send(&s, 0, "Hello world!");
    assert(!link_submit(&a->link, (const uint8_t *)"busy", 4, s.now));
    run(&s, 570);
    assert(a->ack == 1 && a->retry == 0 && b->rx == 1);
    assert(b->delivered.len == 12 && !memcmp(b->delivered.body, "Hello world!", 12));
    send(&s, 1, "Back again.");
    run(&s, 750);
    assert(b->ack == 1 && a->rx == 1);

    static const char test_text[] = "00 / 55 / FF";
    send(&s, 0, test_text);
    run(&s, 570);
    assert(a->ack == 2 && b->rx == 2 && b->delivered.type == FRAME_DATA);
    assert(b->delivered.len == sizeof(test_text) - 1);
    assert(!memcmp(b->delivered.body, test_text, sizeof(test_text) - 1));

    char long_message[65];
    memset(long_message, 'X', 64);
    long_message[64] = 0;
    send(&s, 0, long_message);
    run(&s, 1700);
    assert(a->ack == 3 && b->delivered.len == 64 && b->rx == 3);

    initialize(&s, 0);
    b->drop_ack = 1;
    send(&s, 0, "ACK may be lost");
    run(&s, 2100);
    assert(a->ack == 1 && a->retry == 1 && b->rx == 1 && b->dup == 1);

    initialize(&s, 0);
    a->corrupt_data = 1;
    send(&s, 0, "CRC");
    run(&s, 1700);
    assert(b->bad == 1 && b->rx == 1 && a->retry == 1 && a->ack == 1);

    initialize(&s, 0);
    s.blocked = true;
    send(&s, 0, "No light");
    run(&s, 3400);
    assert(a->sends == 4 && a->retry == 3 && a->fail == 1 && b->rx == 0 && a->ack == 0);

    initialize(&s, UINT32_MAX - 120u);
    send(&s, 0, "A starts");
    send(&s, 1, "B starts");
    run(&s, 5900);
    assert(a->ack == 1 && b->ack == 1 && a->rx == 1 && b->rx == 1);
    puts("PASS: CRC-8, bidirectional text, test text, max payload, ACK deduplication, damaged frames, blocked links, simultaneous sends, timer wrap.");
}
