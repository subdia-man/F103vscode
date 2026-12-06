#include "MCP2515CAN.hpp"
#include <cstring>

GPIO_TypeDef* const MCP2515CAN::csPort_ = GPIOB;

void MCP2515CAN::SelectChip() {
    HAL_GPIO_WritePin(csPort_, csPin_, GPIO_PIN_RESET);
}

void MCP2515CAN::DeselectChip() {
    HAL_GPIO_WritePin(csPort_, csPin_, GPIO_PIN_SET);
}

void MCP2515CAN::WriteRegUnsafe(uint8_t address, uint8_t value) {
    uint8_t txData[3] = { cmdWrite_, address, value };
    SelectChip();
    HAL_SPI_Transmit(spiHandle_, txData, 3, spiTimeout_);
    DeselectChip();
}

uint8_t MCP2515CAN::ReadRegUnsafe(uint8_t address) {
    uint8_t txData[2] = { cmdRead_, address };
    uint8_t rxValue = 0;

    SelectChip();
    HAL_SPI_Transmit(spiHandle_, txData, 2, spiTimeout_);
    HAL_SPI_Receive(spiHandle_, &rxValue, 1, spiTimeout_);
    DeselectChip();

    return rxValue;
}

void MCP2515CAN::BitModifyUnsafe(uint8_t address, uint8_t mask, uint8_t data) {
    uint8_t txData[4] = { cmdBitModify_, address, mask, data };
    SelectChip();
    HAL_SPI_Transmit(spiHandle_, txData, 4, spiTimeout_);
    DeselectChip();
}

uint8_t MCP2515CAN::ReadStatusUnsafe() {
    uint8_t cmd = cmdReadStatus_;
    uint8_t status = 0;

    SelectChip();
    HAL_SPI_Transmit(spiHandle_, &cmd, 1, spiTimeout_);
    HAL_SPI_Receive(spiHandle_, &status, 1, spiTimeout_);
    DeselectChip();

    return status;
}

void MCP2515CAN::Reset() {
    uint8_t cmd = cmdReset_;
    SelectChip();
    HAL_SPI_Transmit(spiHandle_, &cmd, 1, spiTimeout_);
    DeselectChip();
    vTaskDelay(pdMS_TO_TICKS(5));
}

void MCP2515CAN::WriteRegister(uint8_t address, uint8_t value) {
    if (xSemaphoreTake(spiMutex_, pdMS_TO_TICKS(spiTimeout_)) == pdTRUE) {
        WriteRegUnsafe(address, value);
        xSemaphoreGive(spiMutex_);
    }
}

uint8_t MCP2515CAN::ReadRegister(uint8_t address) {
    uint8_t val = 0;
    if (xSemaphoreTake(spiMutex_, pdMS_TO_TICKS(spiTimeout_)) == pdTRUE) {
        val = ReadRegUnsafe(address);
        xSemaphoreGive(spiMutex_);
    }
    return val;
}

void MCP2515CAN::SetStandardFilterUnsafe(uint8_t baseAddress, uint16_t id) {
    WriteRegUnsafe(baseAddress + 0, static_cast<uint8_t>(id >> 3));
    WriteRegUnsafe(baseAddress + 1, static_cast<uint8_t>((id & 0x07) << 5));
    WriteRegUnsafe(baseAddress + 2, 0x00);
    WriteRegUnsafe(baseAddress + 3, 0x00);
}

void MCP2515CAN::SetStandardMaskUnsafe(uint8_t baseAddress, uint16_t mask) {
    WriteRegUnsafe(baseAddress + 0, static_cast<uint8_t>(mask >> 3));
    WriteRegUnsafe(baseAddress + 1, static_cast<uint8_t>((mask & 0x07) << 5));
    WriteRegUnsafe(baseAddress + 2, 0x00);
    WriteRegUnsafe(baseAddress + 3, 0x00);
}

bool MCP2515CAN::InitObdFilter() {
    if (rxSemaphore_ == nullptr) {
        rxSemaphore_ = xSemaphoreCreateBinary();
    }
    if (spiMutex_ == nullptr) {
        spiMutex_ = xSemaphoreCreateMutex();
    }
    if (rxSemaphore_ == nullptr || spiMutex_ == nullptr) {
        return false;
    }

    if (xSemaphoreTake(spiMutex_, pdMS_TO_TICKS(100)) != pdTRUE) {
        return false;
    }

    DeselectChip();
    vTaskDelay(pdMS_TO_TICKS(1));

    Reset();

    // 500 кбит/с при кварце 8 МГц
    WriteRegUnsafe(regCnf1_, 0x00);
    WriteRegUnsafe(regCnf2_, 0x90);
    WriteRegUnsafe(regCnf3_, 0x02);

    // Маски 0x7FF (проверка всех 11 бит ID)
    SetStandardMaskUnsafe(regRxM0SidH_, 0x7FF);
    SetStandardMaskUnsafe(regRxM1SidH_, 0x7FF);

    // Фильтры на 0x7DF и 0x7E0 для обоих буферов
    SetStandardFilterUnsafe(regRxF0SidH_, 0x7DF);
    SetStandardFilterUnsafe(regRxF1SidH_, 0x7E0);
    SetStandardFilterUnsafe(regRxF2SidH_, 0x7DF);
    SetStandardFilterUnsafe(regRxF3SidH_, 0x7E0);
    SetStandardFilterUnsafe(regRxF4SidH_, 0x7DF);
    SetStandardFilterUnsafe(regRxF5SidH_, 0x7E0);

    // Включение фильтрации и перелива BUKT из RXB0 в RXB1
    WriteRegUnsafe(regRxB0Ctrl_, 0x04);
    WriteRegUnsafe(regRxB1Ctrl_, 0x00);

    // Очистка флагов и разрешение прерываний RX0IE и RX1IE (активный низкий уровень на INT)
    WriteRegUnsafe(regCanIntF_, 0x00);
    WriteRegUnsafe(regCanIntE_, 0x03);

    // Перевод в Normal Mode
    WriteRegUnsafe(regCanCtrl_, 0x00);

    TickType_t startTick = xTaskGetTickCount();
    bool success = false;
    while ((xTaskGetTickCount() - startTick) < pdMS_TO_TICKS(50)) {
        if ((ReadRegUnsafe(regCanStat_) & 0xE0) == 0x00) {
            success = true;
            break;
        }
    }
    _isInitted = true;
    xSemaphoreGive(spiMutex_);
    return success;
}

void MCP2515CAN::NotifyFromISR() {
    if (rxSemaphore_ != nullptr) {
        BaseType_t xHigherPriorityTaskWoken = pdFALSE;
        xSemaphoreGiveFromISR(rxSemaphore_, &xHigherPriorityTaskWoken);
        portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
    }
}

bool MCP2515CAN::WaitForInterrupt(uint32_t timeoutMs) {
    if (rxSemaphore_ == nullptr) {
        return false;
    }
    TickType_t ticks = (timeoutMs == portMAX_DELAY) ? portMAX_DELAY : pdMS_TO_TICKS(timeoutMs);
    return (xSemaphoreTake(rxSemaphore_, ticks) == pdTRUE);
}

void MCP2515CAN::ReadRxBufferUnsafe(uint8_t readCmd, CanMessage& msg) {
    uint8_t raw[13] = {0}; // 4 байта ID + 1 байт DLC + 8 байт данных

    SelectChip();
    HAL_SPI_Transmit(spiHandle_, &readCmd, 1, spiTimeout_);
    HAL_SPI_Receive(spiHandle_, raw, 13, spiTimeout_);
    DeselectChip(); // По фронту CS флаг RX0IF или RX1IF сбрасывается автоматически

    // Сборка 11-битного стандартного ID из SIDH (raw[0]) и SIDL (raw[1])
    msg.id = (static_cast<uint16_t>(raw[0]) << 3) | (raw[1] >> 5);
    msg.isRtr = (raw[4] & 0x40) != 0;
    msg.dlc = raw[4] & 0x0F;
    if (msg.dlc > 8) {
        msg.dlc = 8;
    }
    std::memcpy(msg.data, &raw[5], msg.dlc);
}

bool MCP2515CAN::ReadMessage(CanMessage& msg) {
    if (xSemaphoreTake(spiMutex_, pdMS_TO_TICKS(spiTimeout_)) != pdTRUE) {
        return false;
    }

    bool hasMessage = false;
    uint8_t status = ReadStatusUnsafe();

    // Бит 0: RX0IF (сообщение в буфере RXB0)
    // Бит 1: RX1IF (сообщение в буфере RXB1)
    if (status & 0x01) {
        ReadRxBufferUnsafe(cmdReadRxB0_, msg);
        hasMessage = true;
    } else if (status & 0x02) {
        ReadRxBufferUnsafe(cmdReadRxB1_, msg);
        hasMessage = true;
    }

    // Если в микросхеме возникло переполнение, сбрасываем флаги ошибок (EFLG)
    uint8_t intFlags = ReadRegUnsafe(regCanIntF_);
    if (intFlags & 0x20) { // ERRIF
        BitModifyUnsafe(0x2D, 0xC0, 0x00); // Сброс RX0OVR и RX1OVR в регистре EFLG (0x2D)
        BitModifyUnsafe(regCanIntF_, 0x20, 0x00);
    }

    xSemaphoreGive(spiMutex_);
    return hasMessage;
}

bool MCP2515CAN::SendMessage(const uint8_t* data, uint8_t dlc, uint16_t id) {
    if (dlc > 8 || (dlc > 0 && data == nullptr)) {
        return false;
    }

    if (xSemaphoreTake(spiMutex_, pdMS_TO_TICKS(spiTimeout_)) != pdTRUE) {
        return false;
    }

    // Проверяем, свободен ли буфер передачи TXB0 (бит TXREQ = 0x08 должен быть 0)
    TickType_t startTick = xTaskGetTickCount();
    while ((ReadRegUnsafe(regTxB0Ctrl_) & 0x08) != 0) {
        if ((xTaskGetTickCount() - startTick) > pdMS_TO_TICKS(20)) {
            xSemaphoreGive(spiMutex_);
            return false; // Буфер занят
        }
        vTaskDelay(pdMS_TO_TICKS(1));
    }

    // Формируем пакет для команды LOAD TX BUFFER (начиная с TXB0SIDH)
    uint8_t txFrame[14] = {0};
    txFrame[0] = cmdLoadTxB0_;
    txFrame[1] = static_cast<uint8_t>(id >> 3);          // TXB0SIDH
    txFrame[2] = static_cast<uint8_t>((id & 0x07) << 5); // TXB0SIDL (EXIDE = 0)
    txFrame[3] = 0x00;                                   // TXB0EID8
    txFrame[4] = 0x00;                                   // TXB0EID0
    txFrame[5] = dlc & 0x0F;                             // TXB0DLC (RTR = 0)

    if (dlc > 0) {
        std::memcpy(&txFrame[6], data, dlc);
    }

    SelectChip();
    HAL_SPI_Transmit(spiHandle_, txFrame, 6 + dlc, spiTimeout_);
    DeselectChip();

    // Команда RTS (Request-to-Send) для TXB0
    uint8_t rtsCmd = cmdRtsTxB0_;
    SelectChip();
    HAL_SPI_Transmit(spiHandle_, &rtsCmd, 1, spiTimeout_);
    DeselectChip();

    xSemaphoreGive(spiMutex_);
    return true;
}
