#pragma once

#include <cstdint>
#include <cstring>
#include <cstdio>
#include "main.h"
#include "IOBDIIInterfaceRespondent.hpp"
#include "ObdIIProtocolArbiter.hpp"
#include "etl/circular_buffer.h"

static constexpr uint8_t  RX_QUEUE_SIZE = 128;
extern UART_HandleTypeDef huart1;

class Elm327BleRespondent : public IOBDIIInterfaceRespondent {
public:
    Elm327BleRespondent() = default;
    explicit Elm327BleRespondent(ObdIIProtocolArbiter& arbiter) : _arbiter(&arbiter) {}

    void SetArbiter(ObdIIProtocolArbiter& arbiter) { _arbiter = &arbiter; }

    void Init() override;
    uint8_t* RecognizeRequestAndGetResponse(uint8_t* data, uint8_t size) override;

    // Вызывается в цикле задачи FreeRTOS (каждые 5 мс)
    void Step();

    // Вызывается из HAL_UART_RxCpltCallback для USART1
    void OnUartRxCompleteFromIsr();
    void OnUartErrorFromIsr();

    bool IsConnected() const { return _isConnected; }

private:
    static constexpr uint16_t  RX_QUEUE_SIZE       = 512;
    static constexpr uint8_t  CMD_BUF_SIZE        = 48;
    static constexpr uint32_t SESSION_TIMEOUT_MS  = 8000; // Таймаут неактивности CarScanner/Torque (8 сек)

    ObdIIProtocolArbiter* _arbiter = nullptr;

    etl::circular_buffer<uint8_t, RX_QUEUE_SIZE> _rxQueue;
    uint8_t _rxByteTmp = 0;

    char     _cmdBuf[CMD_BUF_SIZE] = {0};
    uint8_t  _cmdLen = 0;

    bool     _isConnected = false;
    uint32_t _lastActivityTick = 0;

    // Настройки состояния эмулятора ELM327
    bool _echoEnabled    = true;
    bool _linefeedEnabled = false;
    bool _spacesEnabled  = true;
    bool _headersEnabled = false;
    
    uint8_t  _studioBinBuf[64] = {0};
    uint8_t  _studioBinLen = 0;
    bool     _receivingStudioFrame = false;
    uint32_t _lastStudioByteTick = 0;


    void StartUartRxIt();
    void SendString(const char* str);
    void SendElmPrompt(const char* body);

    void ProcessCommandLine(char* line);
    void HandleAtCommand(const char* cmd);
    void HandleObdHexCommand(const char* cmd);

    uint8_t ParseHexBytes(const char* str, uint8_t* outBytes, uint8_t maxBytes);
    int8_t  HexCharToNibble(char c);
};