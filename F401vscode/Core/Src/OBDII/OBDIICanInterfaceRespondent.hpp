#pragma once

#include "IOBDIIInterfaceRespondent.hpp"
#include "ObdIIProtocolArbiter.hpp"
#include "MCP2515CAN.hpp"

#define ORDINARY_CAN_MSG_SIZE 8

class OBDIICanInterfaceRespondent : public IOBDIIInterfaceRespondent {
    uint8_t _responseMsgBuffer[ORDINARY_CAN_MSG_SIZE] = {0};
    ObdIIProtocolArbiter* _arbiter = nullptr;
    bool _isConnected = false;

public:
    OBDIICanInterfaceRespondent() = default;
    explicit OBDIICanInterfaceRespondent(ObdIIProtocolArbiter& arbiter) : _arbiter(&arbiter) {}

    void SetArbiter(ObdIIProtocolArbiter& arbiter) { _arbiter = &arbiter; }

    void Init() override;
    uint8_t* RecognizeRequestAndGetResponse(uint8_t* data, uint8_t size) override;
    bool IsConnected();
    void SetConnected(bool isConnected);
};