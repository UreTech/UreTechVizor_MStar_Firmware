#ifndef UNKNOWN_UTIL_H
#define UNKNOWN_UTIL_H

#include <stdint.h>

// i think this function is for some sort of mmio register access but im not sure
uint16_t _SPI_FLASH_RELATED_MCU_register_something(uint32_t val);
void _SPI_FLASH_RELATED_MCU_register_clear(void);

void green_led(char state);
void orange_led(char state);

char power_key_status(void);

void fault_wait_inf(void);

void green_led_blinking(char state);
void orange_led_blinking(char state);
void led_blinking_routine(void);

// abs(a - b)
uint16_t diff16(uint16_t a, uint16_t b);
uint32_t diff32(uint32_t a, uint32_t b);

#endif