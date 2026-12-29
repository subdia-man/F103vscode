#pragma once

#include <cstdint>
#include <cstring>
#include <cstdio>
#include "main.h"
#include "FreeRTOS.h"
#include "task.h"
#include "IOBDIIInterfaceRespondent.hpp"
#include "ObdIIProtocolArbiter.hpp"
#include "etl/circular_buffer.h"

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
    uint32_t GetDroppedOverflowBytes() const { return _rxOverflowDropped; }
    uint32_t GetBlockedSpamCommands() const { return _spamBlockedCount; }

private:
    static constexpr uint16_t RX_QUEUE_SIZE       = 512;
    static constexpr uint8_t  CMD_BUF_SIZE        = 48;
    static constexpr uint16_t MAX_BYTES_PER_STEP  = 96;   // Лимит обработки за 1 тик задачи (защита от зависания)
    static constexpr uint32_t SESSION_TIMEOUT_MS  = 8000; // Таймаут неактивности (8 сек)

    // Параметры антиспама (Token Bucket для внешних ELM327-запросов)
    static constexpr float    SPAM_MAX_TOKENS     = 12.0f;
    static constexpr float    SPAM_REFILL_PER_SEC = 25.0f; // Не более 25 внешних команд/сек

    ObdIIProtocolArbiter* _arbiter = nullptr;

    etl::circular_buffer<uint8_t, RX_QUEUE_SIZE> _rxQueue;
    uint8_t _rxByteTmp = 0;

    char     _cmdBuf[CMD_BUF_SIZE] = {0};
    uint8_t  _cmdLen = 0;
    bool     _cmdOverflow = false; // Флаг переполнения строки (отбрасываем мусор до \r)

    bool     _isConnected = false;
    uint32_t _lastActivityTick = 0;

    // Состояние антиспам-фильтра
    float    _spamTokens       = SPAM_MAX_TOKENS;
    uint32_t _lastTokenTick    = 0;
    uint32_t _rxOverflowDropped = 0;
    uint32_t _spamBlockedCount  = 0;

    // Настройки состояния эмулятора ELM327
    bool _echoEnabled     = true;
    bool _linefeedEnabled = false;
    bool _spacesEnabled   = true;
    bool _headersEnabled  = false;

    uint8_t  _studioBinBuf[64] = {0};
    uint8_t  _studioBinLen = 0;
    bool     _receivingStudioFrame = false;
    uint32_t _lastStudioByteTick = 0;

    void StartUartRxIt();
    void SendString(const char* str);
    void SendElmPrompt(const char* body);
    bool ConsumeSpamToken(uint32_t nowTick);

    void ProcessCommandLine(char* line, bool isInternalPoll);
    void HandleAtCommand(const char* cmd);
    void HandleObdHexCommand(const char* cmd);

    uint8_t ParseHexBytes(const char* str, uint8_t* outBytes, uint8_t maxBytes);
    int8_t  HexCharToNibble(char c);
};