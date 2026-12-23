#include "board.h"
// USART3 uses DMA1 channel 4, RX stream 1 and TX stream 3. Buffers must live in SRAM.
static uint8_t tx[8], rx[13];
static bool dma_start(DMA_Stream_TypeDef *stream, uint8_t *buf, uint16_t n, bool send) {
    DMA_Cmd(stream, DISABLE);
    uint32_t start = DWT->CYCCNT;
    while (DMA_GetCmdStatus(stream) == ENABLE)
        if (DWT->CYCCNT - start > 16000u)
            return false;
    DMA_ClearFlag(stream, send ? (DMA_FLAG_TCIF3 | DMA_FLAG_HTIF3 | DMA_FLAG_TEIF3 |
                                  DMA_FLAG_DMEIF3 | DMA_FLAG_FEIF3)
                               : (DMA_FLAG_TCIF1 | DMA_FLAG_HTIF1 | DMA_FLAG_TEIF1 |
                                  DMA_FLAG_DMEIF1 | DMA_FLAG_FEIF1));
    DMA_InitTypeDef c;
    DMA_StructInit(&c);
    c.DMA_Channel = DMA_Channel_4;
    c.DMA_PeripheralBaseAddr = (uint32_t)&USART3->DR;
    c.DMA_Memory0BaseAddr = (uint32_t)buf;
    c.DMA_MemoryInc = DMA_MemoryInc_Enable;
    c.DMA_BufferSize = n;
    c.DMA_DIR = send ? DMA_DIR_MemoryToPeripheral : DMA_DIR_PeripheralToMemory;
    DMA_Init(stream, &c);
    DMA_Cmd(stream, ENABLE);
    return true;
}
static MbStatus exchange(uint16_t pm[4], uint8_t *ex) {
    (void)USART3->SR;
    (void)USART3->DR;
    if (!dma_start(DMA1_Stream1, rx, sizeof rx, false))
        return MB_TIMEOUT;
    USART_DMACmd(USART3, USART_DMAReq_Rx, ENABLE);
    GPIO_SetBits(GPIOB, GPIO_Pin_12);
    delay_us(10);
    USART_ClearFlag(USART3, USART_FLAG_TC);
    bool done = dma_start(DMA1_Stream3, tx, sizeof tx, true);
    if (done) {
        USART_DMACmd(USART3, USART_DMAReq_Tx, ENABLE);
        uint32_t start = DWT->CYCCNT;
        // DMA completion only means DR is loaded. Wait for the final stop bit before switching
        // direction.
        while (DMA_GetCurrDataCounter(DMA1_Stream3) || !(USART3->SR & USART_SR_TC)) {
            if (DWT->CYCCNT - start > 1600000u) {
                done = false;
                break;
            }
        }
    }
    GPIO_ResetBits(GPIOB, GPIO_Pin_12);
    USART_DMACmd(USART3, USART_DMAReq_Tx, DISABLE);
    DMA_Cmd(DMA1_Stream3, DISABLE);
    if (done)
        for (unsigned i = 0; i < 150; i++) {
            uint16_t left = DMA_GetCurrDataCounter(DMA1_Stream1);
            if (!left || (left == 8 && rx[1] == 0x83))
                break;
            vTaskDelay(EVERY_MS(1));
        }
    USART_DMACmd(USART3, USART_DMAReq_Rx, DISABLE);
    DMA_Cmd(DMA1_Stream1, DISABLE);
    if (!done)
        return MB_TIMEOUT;
    return mb_read(AIR_ID, rx, sizeof rx - DMA_GetCurrDataCounter(DMA1_Stream1), pm, ex);
}
MbStatus air_read(uint16_t pm[4], uint8_t *ex) {
    MbStatus status = MB_TIMEOUT;
    mb_request(AIR_ID, AIR_FIRST_REG, tx);
    *ex = 0;
    for (int i = 0; i < 3; i++) {
        status = exchange(pm, ex);
        if (status == MB_OK || status == MB_EXCEPTION)
            break;
        vTaskDelay(EVERY_MS(10));
    }
    return status;
}
