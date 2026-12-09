#ifndef LIFI_BOARD_H
#define LIFI_BOARD_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void board_init(void);
uint32_t board_millis(void);
uint32_t board_seed(void);
void console_write(const void *data, size_t size);
int console_read(void);
int optical_read(void);
void optical_start(void *context, const uint8_t *wire, uint8_t count);
bool optical_busy(void *context);
void optical_pump(void);

void oled_init(void);
bool oled_present(void);
void oled_show(const char *status, const uint8_t *text, size_t length);
void oled_pump(void);
bool board_oled_write(uint8_t address, uint8_t control, const uint8_t *data, size_t count);

#endif
