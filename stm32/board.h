#pragma once
#include "env.h"
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include "stm32f4xx.h"
#include "stm32f4xx_gpio.h"
#include "stm32f4xx_rcc.h"
#include "stm32f4xx_spi.h"
#include "stm32f4xx_usart.h"
#include "stm32f4xx_dma.h"
#include "stm32f4xx_i2c.h"

// Example only. Check these against the meter register map before powering up.
#define AIR_ID 1
#define AIR_FIRST_REG 0
#define AIR_BAUD 9600
#define PANEL_X 0
#define PANEL_Y 0
#define EVERY_MS(ms) pdMS_TO_TICKS(ms)
void board_init(void);
void alt(GPIO_TypeDef *g, uint8_t pin, uint8_t af, bool od);
void output(GPIO_TypeDef *g, uint16_t mask);
void delay_us(uint32_t us);
bool aht_read(int16_t *t, uint16_t *rh);
MbStatus air_read(uint16_t pm[4], uint8_t *exception);
void panel_init(void);
void panel_row(unsigned row, const char *text);
void station_start(void);
