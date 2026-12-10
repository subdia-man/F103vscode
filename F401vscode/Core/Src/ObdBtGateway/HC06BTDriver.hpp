#ifndef HC06_BT_DRIVER_HPP
#define HC06_BT_DRIVER_HPP

#include "stm32f4xx_hal.h"
#include <cstdint>
#include <cstring>

class HC06BTDriver {
public:
    HC06BTDriver();
    ~HC06BTDriver() = default;

    bool Init();

    // Базовые методы для проверки работы и настройки модуля
    bool SendString(const char* Data);
    bool SendATCommand(const char* Command, char* ResponseBuffer, uint16_t BufferSize, uint32_t Timeout = 1000);

private:
    
};

#endif // HC06_BT_DRIVER_HPP
