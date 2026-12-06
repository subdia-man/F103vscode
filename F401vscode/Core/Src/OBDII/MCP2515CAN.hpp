#pragma once

#include <cstdint>
#include "main.h"
#include "FreeRTOS.h"
#include "semphr.h"

extern SPI_HandleTypeDef hspi3;

struct CanMessage {
    uint16_t id = 0;
    uint8_t dlc = 0;
    uint8_t data[8] = {0};
    bool isRtr = false;
};

class MCP2515CAN {
public:
    MCP2515CAN() = default;

    // Инициализация (8 МГц, 500 кбит/с, фильтры на 0x7DF и 0x7E0)
    bool InitObdFilter();

    // Вызывать из HAL_GPIO_EXTI_Callback при срабатывании PB13
    void NotifyFromISR();

    // Ожидание прерывания INT (вызывать в задаче FreeRTOS)
    bool WaitForInterrupt(uint32_t timeoutMs = portMAX_DELAY);

    // Чтение одного принятого сообщения из RXB0 или RXB1
    bool ReadMessage(CanMessage& msg);

    // Отправка сообщения (по умолчанию ID = 0x7E8)
    bool SendMessage(const uint8_t* data, uint8_t dlc, uint16_t id = 0x7E8);

    // Базовые регистровые операции
    void Reset();
    void WriteRegister(uint8_t address, uint8_t value);
    uint8_t ReadRegister(uint8_t address);

    bool IsInitted() {
        return _isInitted;
    }

private:
    bool _isInitted = false;
    static constexpr SPI_HandleTypeDef* spiHandle_ = &hspi3;
    static GPIO_TypeDef* const csPort_;
    static constexpr uint16_t csPin_ = GPIO_PIN_12;
    static constexpr uint16_t intPin_ = GPIO_PIN_13;
    static constexpr uint32_t spiTimeout_ = 50;

    SemaphoreHandle_t rxSemaphore_ = nullptr;
    SemaphoreHandle_t spiMutex_ = nullptr;

    // Адреса регистров
    static constexpr uint8_t regCanCtrl_  = 0x0F;
    static constexpr uint8_t regCanStat_  = 0x0E;
    static constexpr uint8_t regCnf1_     = 0x2A;
    static constexpr uint8_t regCnf2_     = 0x29;
    static constexpr uint8_t regCnf3_     = 0x28;
    static constexpr uint8_t regCanIntE_  = 0x2B;
    static constexpr uint8_t regCanIntF_  = 0x2C;
    static constexpr uint8_t regTxB0Ctrl_ = 0x30;
    static constexpr uint8_t regRxB0Ctrl_ = 0x60;
    static constexpr uint8_t regRxB1Ctrl_ = 0x70;

    // Фильтры и маски
    static constexpr uint8_t regRxF0SidH_ = 0x00;
    static constexpr uint8_t regRxF1SidH_ = 0x04;
    static constexpr uint8_t regRxF2SidH_ = 0x08;
    static constexpr uint8_t regRxF3SidH_ = 0x10;
    static constexpr uint8_t regRxF4SidH_ = 0x14;
    static constexpr uint8_t regRxF5SidH_ = 0x18;
    static constexpr uint8_t regRxM0SidH_ = 0x20;
    static constexpr uint8_t regRxM1SidH_ = 0x24;

    // Команды SPI MCP2515
    static constexpr uint8_t cmdReset_      = 0xC0;
    static constexpr uint8_t cmdRead_       = 0x03;
    static constexpr uint8_t cmdWrite_      = 0x02;
    static constexpr uint8_t cmdBitModify_  = 0x05;
    static constexpr uint8_t cmdReadStatus_ = 0xA0;
    static constexpr uint8_t cmdReadRxB0_   = 0x90; // Чтение с RXB0SIDH (автосброс RX0IF)
    static constexpr uint8_t cmdReadRxB1_   = 0x94; // Чтение с RXB1SIDH (автосброс RX1IF)
    static constexpr uint8_t cmdLoadTxB0_   = 0x40; // Запись с TXB0SIDH
    static constexpr uint8_t cmdRtsTxB0_    = 0x81; // Запрос на отправку TXB0

    // Внутренние методы без захвата мьютекса
    void SelectChip();
    void DeselectChip();
    void WriteRegUnsafe(uint8_t address, uint8_t value);
    uint8_t ReadRegUnsafe(uint8_t address);
    void BitModifyUnsafe(uint8_t address, uint8_t mask, uint8_t data);
    uint8_t ReadStatusUnsafe();
    void ReadRxBufferUnsafe(uint8_t readCmd, CanMessage& msg);
    void SetStandardFilterUnsafe(uint8_t baseAddress, uint16_t id);
    void SetStandardMaskUnsafe(uint8_t baseAddress, uint16_t mask);
};
