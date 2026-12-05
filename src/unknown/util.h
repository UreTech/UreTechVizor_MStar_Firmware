#ifndef UNKNOWN_UTIL_H
#define UNKNOWN_UTIL_H

#include <stdint.h>

// i think this function is for some sort of mmio register access but im not sure
uint16_t _SPI_FLASH_RELATED_MCU_register_something(uint32_t val);
void _SPI_FLASH_RELATED_MCU_register_clear(void);

void set_green_led(char state);
void set_orange_led(char state);

char power_key_status();

void fault_wait_inf(void);

#endif