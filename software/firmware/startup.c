#include <stddef.h>
#include <stdint.h>

extern uint32_t _stack_top, _data_load, _data_start, _data_end, _bss_start, _bss_end;
extern int main(void);
void Reset_Handler(void);
void SysTick_Handler(void);
void USART1_IRQHandler(void);
void USART2_IRQHandler(void);

static void unexpected_interrupt(void)
{
    for (;;)
        __asm__ volatile("wfi");
}

__attribute__((section(".isr_vector"), used))
const uintptr_t vectors[16 + 102] = {
    [0] = (uintptr_t)&_stack_top,
    [1] = (uintptr_t)Reset_Handler,
    [2 ... 14] = (uintptr_t)unexpected_interrupt,
    [15] = (uintptr_t)SysTick_Handler,
    [16 ... 52] = (uintptr_t)unexpected_interrupt,
    [16 + 37] = (uintptr_t)USART1_IRQHandler,
    [16 + 38] = (uintptr_t)USART2_IRQHandler,
    [55 ... 117] = (uintptr_t)unexpected_interrupt,
};

void Reset_Handler(void)
{
    __asm__ volatile("cpsid i" ::: "memory");
    const uint32_t *source = &_data_load;
    for (uint32_t *dest = &_data_start; dest < &_data_end;)
        *dest++ = *source++;
    for (uint32_t *dest = &_bss_start; dest < &_bss_end;)
        *dest++ = 0;
    (void)main();
    unexpected_interrupt();
}

/* Compiler runtime for aggregate initialization and copying in freestanding builds. */
void *memcpy(void *dest, const void *source, size_t size)
{
    uint8_t *d = dest;
    const uint8_t *s = source;
    while (size--)
        *d++ = *s++;
    return dest;
}

void *memset(void *dest, int value, size_t size)
{
    uint8_t *d = dest;
    while (size--)
        *d++ = (uint8_t)value;
    return dest;
}

void __aeabi_memcpy(void *d, const void *s, size_t n) { (void)memcpy(d, s, n); }
void __aeabi_memcpy4(void *d, const void *s, size_t n) { (void)memcpy(d, s, n); }
void __aeabi_memcpy8(void *d, const void *s, size_t n) { (void)memcpy(d, s, n); }
void __aeabi_memclr(void *d, size_t n) { (void)memset(d, 0, n); }
void __aeabi_memclr4(void *d, size_t n) { (void)memset(d, 0, n); }
void __aeabi_memclr8(void *d, size_t n) { (void)memset(d, 0, n); }
