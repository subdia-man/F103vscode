#pragma once

#include "IOBDIIInterfaceRespondent.hpp"
#include "ObdIIProtocolArbiter.hpp"
#include "MCP2515CAN.hpp"

#define ORDINARY_CAN_MSG_SIZE 8
#define CAN_ISOTP_MAX_PAYLOAD 40

class OBDIICanInterfaceRespondent : public IOBDIIInterfaceRespondent {
    uint8_t _responseMsgBuffer[ORDINARY_CAN_MSG_SIZE] = {0};
    ObdIIProtocolArbiter* _arbiter = nullptr;
    bool _isConnected = false;

    // Буфер для многокадровой передачи ISO-TP Multi-Frame (Service 0x03 при >= 3 DTC)
    uint8_t _multiPayload[CAN_ISOTP_MAX_PAYLOAD] = {0};
    uint8_t _multiTotalLen = 0;
    uint8_t _multiOffset = 0;
    uint8_t _multiSeqNum = 1;
    bool    _multiInProgress = false;

public:
    OBDIICanInterfaceRespondent() = default;
    explicit OBDIICanInterfaceRespondent(ObdIIProtocolArbiter& arbiter) : _arbiter(&arbiter) {}

    void SetArbiter(ObdIIProtocolArbiter& arbiter) { _arbiter = &arbiter; }

    void Init() override;
    uint8_t* RecognizeRequestAndGetResponse(uint8_t* data, uint8_t size) override;

    // Возвращает true, если есть ещё кадры Consecutive Frame для отправки после Flow Control (0x30)
    bool HasPendingMultiFrame() const { return _multiInProgress; }
    uint8_t* GetNextConsecutiveFrame();

    bool IsConnected();
    void SetConnected(bool isConnected);
};