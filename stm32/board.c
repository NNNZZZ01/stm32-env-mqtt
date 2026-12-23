#include "board.h"
uint32_t SystemCoreClock = 16000000;
void SystemInit(void) {
    SCB->CPACR |= (0xfUL << 20);
    __DSB();
    __ISB();
    SCB->VTOR = FLASH_BASE;
}
void SystemCoreClockUpdate(void) {
    SystemCoreClock = 16000000;
}
void delay_us(uint32_t us) {
    uint32_t start = DWT->CYCCNT;
    while ((uint32_t)(DWT->CYCCNT - start) < us * 16u) {
    }
}
void alt(GPIO_TypeDef *g, uint8_t pin, uint8_t af, bool od) {
    GPIO_InitTypeDef io = {(uint32_t)1 << pin, GPIO_Mode_AF, GPIO_Speed_50MHz,
                           od ? GPIO_OType_OD : GPIO_OType_PP, GPIO_PuPd_UP};
    GPIO_PinAFConfig(g, pin, af);
    GPIO_Init(g, &io);
}
void output(GPIO_TypeDef *g, uint16_t mask) {
    GPIO_InitTypeDef io = {mask, GPIO_Mode_OUT, GPIO_Speed_50MHz, GPIO_OType_PP, GPIO_PuPd_NOPULL};
    GPIO_Init(g, &io);
}
static void uart(USART_TypeDef *u, uint32_t baud) {
    USART_InitTypeDef cfg;
    USART_StructInit(&cfg);
    cfg.USART_BaudRate = baud;
    USART_Init(u, &cfg);
    USART_Cmd(u, ENABLE);
}
void board_init(void) {
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOA | RCC_AHB1Periph_GPIOB | RCC_AHB1Periph_DMA1,
                           ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_USART2 | RCC_APB1Periph_USART3 | RCC_APB1Periph_I2C1,
                           ENABLE);
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_SPI1, ENABLE);
    GPIO_InitTypeDef key = {GPIO_Pin_0, GPIO_Mode_IN, GPIO_Speed_2MHz, GPIO_OType_PP,
                            GPIO_PuPd_DOWN};
    GPIO_Init(GPIOA, &key);
    alt(GPIOA, 2, GPIO_AF_USART2, false);
    alt(GPIOA, 3, GPIO_AF_USART2, false);
    uart(USART2, 115200);
    alt(GPIOB, 10, GPIO_AF_USART3, false);
    alt(GPIOB, 11, GPIO_AF_USART3, false);
    output(GPIOB, GPIO_Pin_12);
    GPIO_ResetBits(GPIOB, GPIO_Pin_12);
    uart(USART3, AIR_BAUD);
    alt(GPIOB, 6, GPIO_AF_I2C1, true);
    alt(GPIOB, 7, GPIO_AF_I2C1, true);
}
