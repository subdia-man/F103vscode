#pragma once

#include <cstdint>
#include <cstring>
#include "main.h"
#include "IOBDIIInterfaceRespondent.hpp"
#include "ObdIIProtocolArbiter.hpp"
#include "etl/circular_buffer.h"

extern UART_HandleTypeDef huart2;

enum class KLineProtocolMode : uint8_t {
    Disconnected = 0,
    WaitKeyWordInv,    // Ожидание инвертированного ключевого байта (~0x08 = 0xF7) при 5-Baud Init
    ConnectedIso9141,  // Активная сессия ISO 9141-2
    ConnectedKwp2000   // Активная сессия ISO 14230-4 (Fast Init)
};

class KLineInterfaceRespondent : public IOBDIIInterfaceRespondent {
public:
    KLineInterfaceRespondent() = default;
    explicit KLineInterfaceRespondent(ObdIIProtocolArbiter& arbiter) : _arbiter(&arbiter) {}

    void SetArbiter(ObdIIProtocolArbiter& arbiter) { _arbiter = &arbiter; }

    void Init() override;
    uint8_t* RecognizeRequestAndGetResponse(uint8_t* data, uint8_t size) override;

    // Вызывается в цикле задачи FreeRTOS (каждые 2–5 мс)
    void Step();

    // Коллбэки из прерываний (HAL_UART_RxCpltCallback и HAL_GPIO_EXTI_Callback)
    void OnUartRxByteFromIsr(uint8_t byte);
    void OnUartRxCompleteFromIsr() { OnUartRxByteFromIsr(_rxByteTmp); }
    void OnUartErrorFromIsr();
    void OnRxPinEdgeFromIsr(bool isHigh);

    bool IsConnected() const { return _mode == KLineProtocolMode::ConnectedIso9141 || _mode == KLineProtocolMode::ConnectedKwp2000; }
    KLineProtocolMode GetMode() const { return _mode; }

private:
    static constexpr uint8_t  RX_BUFFER_SIZE      = 64;
    static constexpr uint8_t  MAX_FRAME_SIZE      = 32;
    static constexpr uint32_t INTERBYTE_TIMEOUT_MS = 18;   // Таймаут конца кадра P1/P2 (мс)
    static constexpr uint32_t SESSION_TIMEOUT_MS   = 5000; // Таймаут неактивности сканера P3max (5 сек)

    ObdIIProtocolArbiter* _arbiter = nullptr;
    KLineProtocolMode _mode = KLineProtocolMode::Disconnected;

    etl::circular_buffer<uint8_t, RX_BUFFER_SIZE> _rxQueue;
    uint8_t _rxByteTmp = 0;

    uint8_t  _frameBuf[MAX_FRAME_SIZE] = {0};
    uint8_t  _frameLen = 0;
    uint32_t _lastByteTick = 0;
    uint32_t _lastActivityTick = 0;

    // Счётчик байт собственного TX-эха, которые нужно проигнорировать в RX
    volatile uint8_t _echoBytesToIgnore = 0;

    // Измерение импульсов пробуждения на линии RX (EXTI)
    volatile uint32_t _fallingEdgeTick = 0;
    volatile bool     _fastInitPulseDetected = false;
    volatile bool     _fiveBaudInitDetected = false;

    void StartUartRxIt();
    void SendBytes(const uint8_t* data, uint8_t len);
    uint8_t CalcChecksum(const uint8_t* data, uint8_t len) const;

    void ProcessCompletedFrame(const uint8_t* frame, uint8_t len);
    void HandleKwpStartCommunication(const uint8_t* frame, uint8_t len);
    void HandleKwpStopCommunication();
    void HandleObdDiagnosticRequest(uint8_t service, uint8_t pid);
    void SetMode(KLineProtocolMode newMode);
    void HandleObdDiagnosticRequest(uint8_t service, uint8_t pid, uint8_t subParam = 0x00);
};
