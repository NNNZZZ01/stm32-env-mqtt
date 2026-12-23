#include "board.h"
static bool ready;
static void reset_bus(void) {
    I2C_SoftwareResetCmd(I2C1, ENABLE);
    delay_us(5);
    I2C_SoftwareResetCmd(I2C1, DISABLE);
    I2C_InitTypeDef cfg;
    I2C_StructInit(&cfg);
    cfg.I2C_ClockSpeed = 100000;
    cfg.I2C_Ack = I2C_Ack_Enable;
    I2C_Init(I2C1, &cfg);
    I2C_Cmd(I2C1, ENABLE);
}
static bool wait_for(uint16_t flag) {
    uint32_t start = DWT->CYCCNT;
    while (!(I2C1->SR1 & flag)) {
        if ((I2C1->SR1 & (I2C_SR1_AF | I2C_SR1_ARLO | I2C_SR1_BERR)) ||
            DWT->CYCCNT - start > 48000u)
            return false;
    }
    return true;
}
static bool address(bool read) {
    uint32_t start = DWT->CYCCNT;
    while (I2C1->SR2 & I2C_SR2_BUSY)
        if (DWT->CYCCNT - start > 48000u)
            return false;
    I2C_AcknowledgeConfig(I2C1, ENABLE);
    I2C_GenerateSTART(I2C1, ENABLE);
    if (!wait_for(I2C_SR1_SB))
        return false;
    I2C1->DR = (0x38u << 1) | (read ? 1u : 0u);
    if (!wait_for(I2C_SR1_ADDR))
        return false;
    (void)I2C1->SR2;
    return true;
}
static bool command(uint8_t a, uint8_t b, uint8_t c) {
    if (!address(false))
        return false;
    uint8_t data[3] = {a, b, c};
    for (unsigned i = 0; i < 3; i++) {
        if (!wait_for(I2C_SR1_TXE))
            return false;
        I2C_SendData(I2C1, data[i]);
    }
    if (!wait_for(I2C_SR1_BTF))
        return false;
    I2C_GenerateSTOP(I2C1, ENABLE);
    return true;
}
static bool measure(uint8_t r[7]) {
    if (!command(0xac, 0x33, 0))
        return false;
    vTaskDelay(EVERY_MS(90));
    if (!address(true))
        return false;
    for (unsigned i = 0; i < 4; i++) {
        if (!wait_for(I2C_SR1_RXNE))
            return false;
        r[i] = I2C_ReceiveData(I2C1);
    }
    // The F4 receiver needs the NACK scheduled while three bytes remain.
    if (!wait_for(I2C_SR1_BTF))
        return false;
    I2C_AcknowledgeConfig(I2C1, DISABLE);
    r[4] = I2C_ReceiveData(I2C1);
    if (!wait_for(I2C_SR1_BTF))
        return false;
    I2C_GenerateSTOP(I2C1, ENABLE);
    r[5] = I2C_ReceiveData(I2C1);
    r[6] = I2C_ReceiveData(I2C1);
    return true;
}
bool aht_read(int16_t *t, uint16_t *rh) {
    uint8_t raw[7];
    if (!ready) {
        reset_bus();
        vTaskDelay(EVERY_MS(50));
        if (!command(0xbe, 8, 0))
            goto failed;
        vTaskDelay(EVERY_MS(15));
        ready = true;
    }
    if (measure(raw) && aht_decode(raw, t, rh))
        return true;
failed:
    I2C_GenerateSTOP(I2C1, ENABLE);
    ready = false;
    reset_bus();
    return false;
}
