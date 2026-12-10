#include "HC06BTDriver.hpp"

extern UART_HandleTypeDef huart1;

HC06BTDriver::HC06BTDriver() {
    std::memset(&huart1, 0, sizeof(huart1));
}

bool HC06BTDriver::Init() {
    return true;
}

bool HC06BTDriver::SendString(const char* Data) {
    if (Data == nullptr) {
        return false;
    }
    uint16_t Length = static_cast<uint16_t>(std::strlen(Data));
    return (HAL_UART_Transmit(&huart1, reinterpret_cast<const uint8_t*>(Data), Length, HAL_MAX_DELAY) == HAL_OK);
}

bool HC06BTDriver::SendATCommand(const char* Command, char* ResponseBuffer, uint16_t BufferSize, uint32_t Timeout) {
    if (!SendString(Command)) {
        return false;
    }

    if (ResponseBuffer != nullptr && BufferSize > 0) {
        std::memset(ResponseBuffer, 0, BufferSize);
        // HC-06 отвечает без символов \r\n, поэтому чтение идет до таймаута или заполнения буфера
        HAL_UART_Receive(&huart1, reinterpret_cast<uint8_t*>(ResponseBuffer), BufferSize - 1, Timeout);
        return (std::strlen(ResponseBuffer) > 0);
    }

    return true;
}
