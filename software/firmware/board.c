#include "board.h"
#include "link.h"

#define REG32(address) (*(volatile uint32_t *)(uintptr_t)(address))
#define BIT(n) (1u << (n))

enum { CLOCK_HZ = 16000000u, GPIOA = 0x48000000u, GPIOB = 0x48000400u };
enum { OPTICAL = 0x40013800u, CONSOLE = 0x40004400u };
enum { U_CR1 = 0, U_CR2 = 4, U_CR3 = 8, U_BRR = 12,
       U_ISR = 0x1C, U_ICR = 0x20, U_RDR = 0x24, U_TDR = 0x28 };
enum { RX_FULL = BIT(5), TX_EMPTY = BIT(7), TX_COMPLETE = BIT(6),
       RX_ERROR = BIT(0) | BIT(1) | BIT(2) | BIT(3), TX_INVERT = BIT(17) };

enum { RING_MASK = 127u, RING_ERROR = 256 };
typedef struct {
    volatile uint16_t data[RING_MASK + 1];
    volatile uint32_t head, tail;
    volatile bool overflow;
} Ring;

static volatile uint32_t millis;
static Ring optical_rx, console_rx;
static uint8_t optical_tx[LINK_FRAME_MAX], tx_count, tx_pos;

void SysTick_Handler(void)
{
    ++millis;
}

uint32_t board_millis(void)
{
    return millis;
}

uint32_t board_seed(void)
{
    return REG32(0x1FFF7590u) ^ (REG32(0x1FFF7594u) << 5) ^ REG32(0x1FFF7598u);
}

static void pin_mode(uint32_t gpio, unsigned pin, unsigned mode)
{
    const unsigned shift = pin * 2u;
    REG32(gpio) = (REG32(gpio) & ~(3u << shift)) | mode << shift;
}

static void pin_af(uint32_t gpio, unsigned pin, unsigned af)
{
    const uint32_t afr = gpio + 0x20u + (pin / 8u) * 4u;
    const unsigned shift = (pin % 8u) * 4u;
    REG32(afr) = (REG32(afr) & ~(15u << shift)) | af << shift;
    pin_mode(gpio, pin, 2);
}

static void uart_init(uint32_t uart, unsigned baud, bool invert)
{
    REG32(uart + U_CR1) = 0;
    REG32(uart + U_CR2) = invert ? TX_INVERT : 0;
    REG32(uart + U_CR3) = BIT(0); /* Report line errors even without RXNE. */
    REG32(uart + U_BRR) = (CLOCK_HZ + baud / 2u) / baud;
    REG32(uart + U_ICR) = RX_ERROR;
    REG32(uart + U_CR1) = BIT(0) | BIT(2) | BIT(3) | BIT(5); /* UE, RE, TE, RXNEIE */
}

static void uart_irq(uint32_t uart, Ring *ring)
{
    const uint32_t flags = REG32(uart + U_ISR);
    if (!(flags & (RX_FULL | RX_ERROR)))
        return;

    const uint16_t byte = (flags & RX_FULL) ? (uint16_t)(REG32(uart + U_RDR) & 0xFFu) : 0;
    if (flags & RX_ERROR)
        REG32(uart + U_ICR) = flags & RX_ERROR;
    const uint32_t head = ring->head;
    if (((head + 1u) & RING_MASK) == ring->tail) {
        ring->overflow = true;
        return;
    }
    ring->data[head] = (flags & RX_ERROR) ? RING_ERROR : byte;
    ring->head = (head + 1u) & RING_MASK;
}

void USART1_IRQHandler(void)
{
    uart_irq(OPTICAL, &optical_rx);
}

void USART2_IRQHandler(void)
{
    uart_irq(CONSOLE, &console_rx);
}

static int ring_read(Ring *ring)
{
    if (ring->overflow) {
        /* Drop incomplete data so a lost byte cannot turn one command into another. */
        __asm__ volatile("cpsid i" ::: "memory");
        ring->tail = ring->head;
        ring->overflow = false;
        __asm__ volatile("cpsie i" ::: "memory");
        return RING_ERROR;
    }
    const uint32_t tail = ring->tail;
    if (tail == ring->head)
        return -1;
    const uint16_t byte = ring->data[tail];
    ring->tail = (tail + 1u) & RING_MASK;
    return byte;
}

int console_read(void)
{
    return ring_read(&console_rx);
}

int optical_read(void)
{
    return ring_read(&optical_rx);
}

void console_write(const void *data, size_t size)
{
    const uint8_t *p = data;
    while (size--) {
        while (!(REG32(CONSOLE + U_ISR) & TX_EMPTY)) {}
        REG32(CONSOLE + U_TDR) = *p++;
    }
}

void optical_start(void *context, const uint8_t *wire, uint8_t count)
{
    (void)context;
    for (unsigned i = 0; i < count; ++i)
        optical_tx[i] = wire[i];
    tx_pos = 0;
    tx_count = count;
    optical_pump();
}

void optical_pump(void)
{
    if (tx_pos < tx_count && (REG32(OPTICAL + U_ISR) & TX_EMPTY)) {
        REG32(OPTICAL + U_TDR) = optical_tx[tx_pos++];
    }
}

bool optical_busy(void *context)
{
    (void)context;
    if (tx_pos < tx_count)
        return true;
    return !(REG32(OPTICAL + U_ISR) & TX_COMPLETE);
}

static void open_drain(uint32_t gpio, unsigned pin)
{
    REG32(gpio + 0x18u) = BIT(pin); /* Release pin before changing mode. */
    REG32(gpio + 4u) |= BIT(pin);
    const unsigned shift = pin * 2u;
    REG32(gpio + 0x0Cu) = (REG32(gpio + 0x0Cu) & ~(3u << shift)) | 1u << shift;
    pin_mode(gpio, pin, 1);
}

void board_init(void)
{
    /* STM32G431 starts from HSI16 at system reset; both APB clocks have divide-by-one. */
    REG32(0xE000ED08u) = 0x08000000u; /* VTOR */
    REG32(0x4002104Cu) |= BIT(0) | BIT(1); /* GPIOA/B */
    REG32(0x40021058u) |= BIT(17); /* USART2 */
    REG32(0x40021060u) |= BIT(14); /* USART1 */
    (void)REG32(0x40021060u);

    REG32(GPIOA + 0x18u) = BIT(9 + 16); /* RESET stays low until UART drives its inverted idle. */
    pin_mode(GPIOA, 9, 1);
    uart_init(OPTICAL, LINK_BAUD, true);
    pin_af(GPIOA, 9, 7);
    pin_af(GPIOA, 10, 7);
    pin_af(GPIOA, 2, 7);
    pin_af(GPIOA, 3, 7);
    uart_init(CONSOLE, LINK_CONSOLE_BAUD, false);

    open_drain(GPIOA, 15);
    open_drain(GPIOB, 7);
    REG32(0xE000E104u) = BIT(37 - 32) | BIT(38 - 32);
    REG32(0xE000E014u) = CLOCK_HZ / 1000u - 1u;
    REG32(0xE000E018u) = 0;
    REG32(0xE000E010u) = 7; /* Enable, IRQ, CPU clock. */
    __asm__ volatile("cpsie i" ::: "memory");
}

static void line(uint32_t gpio, unsigned pin, bool release)
{
    REG32(gpio + 0x18u) = BIT(pin + (release ? 0u : 16u));
}

static bool line_high(uint32_t gpio, unsigned pin)
{
    return (REG32(gpio + 0x10u) & BIT(pin)) != 0;
}

static void i2c_pause(void)
{
    /* At 16 MHz this keeps SCL below SSD1306's 400 kHz limit. */
    for (volatile unsigned i = 0; i < 16; ++i)
        __asm__ volatile("nop");
}

static bool scl_high(void)
{
    line(GPIOA, 15, true);
    for (unsigned i = 0; i < 48; ++i) {
        if (line_high(GPIOA, 15)) {
            i2c_pause();
            return true;
        }
    }
    return false;
}

static bool i2c_byte(uint8_t value)
{
    for (unsigned i = 0; i < 8; ++i) {
        line(GPIOB, 7, (value & 0x80u) != 0);
        i2c_pause();
        if (!scl_high())
            return false;
        line(GPIOA, 15, false);
        value <<= 1;
    }
    line(GPIOB, 7, true);
    i2c_pause();
    if (!scl_high())
        return false;
    const bool ack = !line_high(GPIOB, 7);
    line(GPIOA, 15, false);
    return ack;
}

bool board_oled_write(uint8_t address, uint8_t control, const uint8_t *data, size_t count)
{
    line(GPIOB, 7, true);
    if (!scl_high() || !line_high(GPIOB, 7))
        return false;
    line(GPIOB, 7, false);
    i2c_pause();
    line(GPIOA, 15, false);

    bool ok = i2c_byte((uint8_t)(address << 1)) && i2c_byte(control);
    for (size_t i = 0; ok && i < count; ++i)
        ok = i2c_byte(data[i]);

    line(GPIOA, 15, false);
    line(GPIOB, 7, false);
    i2c_pause();
    ok = scl_high() && ok;
    line(GPIOB, 7, true);
    i2c_pause();
    return ok;
}
