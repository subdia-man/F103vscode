#include <cstring>
#include "OBDIICanInterfaceRespondent.hpp"

void OBDIICanInterfaceRespondent::Init() {
    memset(_responseMsgBuffer, 0, ORDINARY_CAN_MSG_SIZE);
    if (_arbiter) {
        _arbiter->InitDefault();
    }
}

uint8_t* OBDIICanInterfaceRespondent::RecognizeRequestAndGetResponse(uint8_t* data, uint8_t size) {
    memset(_responseMsgBuffer, 0, ORDINARY_CAN_MSG_SIZE);

    if (!_arbiter || !data || size < 3) {
        return _responseMsgBuffer;
    }

    uint8_t service = data[FRAME_REQUEST_AND_RESPONSE_SERVICE_CELL];
    uint8_t pid     = data[FRAME_REQUEST_AND_RESPONSE_PID_CELL];

    // Формируем ответ начиная с байта 1 (байт 0 — длина PCI в Single Frame ISO-TP)
    uint8_t payloadLen = _arbiter->ProcessRequest(
        service,
        pid,
        &_responseMsgBuffer[FRAME_REQUEST_AND_RESPONSE_SERVICE_CELL],
        ORDINARY_CAN_MSG_SIZE - 1
    );

    if (payloadLen > 0) {
        _responseMsgBuffer[FRAME_DATA_SIZE_CELL] = payloadLen;
    }

    return _responseMsgBuffer;
}

bool OBDIICanInterfaceRespondent::IsConnected() {
    return _isConnected;
}

void OBDIICanInterfaceRespondent::SetConnected(bool isConnected) {
    _isConnected = isConnected;
}