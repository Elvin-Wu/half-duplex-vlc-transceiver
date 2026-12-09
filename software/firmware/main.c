#include "board.h"
#include "link.h"

enum { CONSOLE_LINE_MAX = LINK_PAYLOAD_MAX + 6 };
static Link link;
static uint8_t line[CONSOLE_LINE_MAX];
static uint8_t line_size;
static bool invalid_line, swallow_lf;
static uint8_t last_text[LINK_PAYLOAD_MAX];
static uint8_t last_size;
static uint32_t device_id;
static unsigned received, acknowledged, retries, failed, duplicates, bad_frames, uart_errors;

static void write_str(const char *s)
{
    size_t n = 0;
    while (s[n])
        ++n;
    console_write(s, n);
}

static void write_number(unsigned value)
{
    char buf[10];
    unsigned i = sizeof(buf);
    do {
        buf[--i] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value);
    console_write(buf + i, sizeof(buf) - i);
}

static void write_id(void)
{
    static const char hex[] = "0123456789ABCDEF";
    char id[8];
    for (unsigned i = 0; i < 8; ++i)
        id[i] = hex[(device_id >> (28u - 4u * i)) & 15u];
    console_write(id, sizeof(id));
}

static void ready(void)
{
    write_str("READY ");
    write_id();
    write_str(oled_present() ? " OLED=1\r\n" : " OLED=0\r\n");
}

static void status(void)
{
    write_str("STATUS TX=");
    write_number(acknowledged);
    write_str(" RX=");
    write_number(received);
    write_str(" RETRY=");
    write_number(retries);
    write_str(" FAILED=");
    write_number(failed);
    write_str(" DUP=");
    write_number(duplicates);
    write_str(" BAD=");
    write_number(bad_frames);
    write_str(" UART=");
    write_number(uart_errors);
    write_str("\r\n");
}

static void record(const char *tag, unsigned seq)
{
    write_str(tag);
    write_str(" ");
    write_number(seq);
}

static void oled_status(const char *value)
{
    oled_show(value, last_text, last_size);
}

/* Report link events over USB and on the local display. */
static void event(void *context, LinkEvent what, const Frame *frame, unsigned detail)
{
    (void)context;
    switch (what) {
    case EVENT_SEND:
        record("TX", frame->seq);
        write_str("\r\n");
        oled_status("SENDING");
        break;
    case EVENT_RX:
        ++received;
        record("RX", frame->seq);
        write_str(" ");
        console_write(frame->body, frame->len);
        write_str("\r\n");
        last_size = frame->len;
        for (unsigned i = 0; i < last_size; ++i)
            last_text[i] = frame->body[i];
        oled_status("RECEIVED");
        break;
    case EVENT_ACK:
        ++acknowledged;
        record("ACK", frame->seq);
        write_str("\r\n");
        oled_status("DELIVERED");
        break;
    case EVENT_RETRY:
        ++retries;
        record("RETRY", frame->seq);
        write_str(" ");
        write_number(detail);
        write_str("\r\n");
        oled_status("RETRY");
        break;
    case EVENT_FAILED:
        ++failed;
        record("FAILED", frame->seq);
        write_str("\r\n");
        oled_status("FAILED");
        break;
    case EVENT_BAD_FRAME:
        ++bad_frames;
        break;
    case EVENT_DUPLICATE:
        ++duplicates;
        break;
    }
}

static bool equals(const char *s)
{
    unsigned i = 0;
    while (s[i] && i < line_size && line[i] == (uint8_t)s[i])
        ++i;
    return i == line_size && s[i] == 0;
}

static void submit(const uint8_t *bytes, uint8_t size)
{
    if (!size || size > LINK_PAYLOAD_MAX) {
        write_str("ERROR Use 1-64 printable ASCII characters.\r\n");
        return;
    }
    if (!link_submit(&link, bytes, size, board_millis())) {
        write_str("ERROR Busy; please wait for delivery or failure.\r\n");
        return;
    }
    record("QUEUED", link.outgoing.seq);
    write_str("\r\n");
}

/* Handle console commands and submit all other input as text. */
static void handle_line(void)
{
    if (equals(":id")) {
        ready();
    } else if (equals(":status")) {
        status();
    } else if (equals(":help")) {
        write_str("INFO Enter 1-64 printable ASCII characters; :send :status :id :help\r\n");
    } else if (line_size >= 6 && line[0] == ':' && line[1] == 's' && line[2] == 'e' &&
               line[3] == 'n' && line[4] == 'd' && line[5] == ' ') {
        submit(line + 6, (uint8_t)(line_size - 6u));
    } else {
        submit(line, line_size);
    }
}

static void console_input(int value)
{
    if (value == '\n' && swallow_lf) {
        swallow_lf = false;
        return;
    }
    swallow_lf = value == '\r';
    if (value == '\r' || value == '\n') {
        if (invalid_line)
            write_str("ERROR Use 1-64 printable ASCII characters.\r\n");
        else if (line_size)
            handle_line();
        line_size = 0;
        invalid_line = false;
        return;
    }
    if (invalid_line)
        return;
    if (value == 8 || value == 127) {
        if (line_size)
            --line_size;
        return;
    }
    if (line_size == sizeof(line) || value < 0x20 || value > 0x7e) {
        invalid_line = true;
        return;
    }
    line[line_size++] = (uint8_t)value;
}

int main(void)
{
    board_init();
    device_id = board_seed();
    const LinkIO io = {.start = optical_start, .busy = optical_busy, .event = event};
    link_init(&link, io, device_id);
    while (board_millis() < 80u) {}
    oled_init();
    oled_status("READY");
    ready();

    /* Service the optical link, USB console, and display in small steps. */
    for (;;) {
        optical_pump();
        for (unsigned i = 0; i < 32; ++i) {
            const int value = optical_read();
            if (value < 0)
                break;
            if (value > 255) {
                if (link_receiving(&link)) {
                    ++uart_errors;
                    link_input_error(&link);
                }
            } else {
                link_input(&link, (uint8_t)value, board_millis());
            }
        }
        link_tick(&link, board_millis());
        for (unsigned i = 0; i < 32; ++i) {
            const int value = console_read();
            if (value < 0)
                break;
            console_input(value);
        }
        oled_pump();
    }
}
