#include <cstring>
#include "OBDIICanInterfaceRespondent.hpp"

void OBDIICanInterfaceRespondent::Init() {
    memset(_responseMsgBuffer, 0, ORDINARY_CAN_MSG_SIZE);
    _multiInProgress = false;
    _multiTotalLen = 0;
    _multiOffset = 0;
    if (_arbiter) {
        _arbiter->InitDefault();
    }
}

uint8_t* OBDIICanInterfaceRespondent::RecognizeRequestAndGetResponse(uint8_t* data, uint8_t size) {
    memset(_responseMsgBuffer, 0, ORDINARY_CAN_MSG_SIZE);

    if (!_arbiter || !data || size < 2) {
        return _responseMsgBuffer;
    }

    uint8_t pciType = (data[0] >> 4) & 0x0F;

    // Если сканер прислал Flow Control (0x30) в ответ на наш First Frame
    if (pciType == 0x03 && _multiInProgress) {
        return GetNextConsecutiveFrame();
    }

    // Обычный Single Frame (pciType == 0x00)
    uint8_t sfLen    = data[0] & 0x0F;
    uint8_t service  = data[1];
    uint8_t pid      = (sfLen >= 2 && size >= 3) ? data[2] : 0x00;
    uint8_t subParam = (sfLen >= 3 && size >= 4) ? data[3] : 0x00;

    _multiInProgress = false;
    uint8_t payloadLen = _arbiter->ProcessRequest(service, pid, _multiPayload, CAN_ISOTP_MAX_PAYLOAD, subParam);

    if (payloadLen == 0) {
        return _responseMsgBuffer;
    }

    // Помещается в Single Frame (1..7 байт)
    if (payloadLen <= 7) {
        _responseMsgBuffer[0] = payloadLen;
        memcpy(&_responseMsgBuffer[1], _multiPayload, payloadLen);
        return _responseMsgBuffer;
    }

    // Не помещается в 7 байт -> формируем First Frame (0x10 | HiLen, LoLen, первые 6 байт данных)
    _responseMsgBuffer[0] = static_cast<uint8_t>(0x10 | ((payloadLen >> 8) & 0x0F));
    _responseMsgBuffer[1] = static_cast<uint8_t>(payloadLen & 0xFF);
    memcpy(&_responseMsgBuffer[2], _multiPayload, 6);

    _multiTotalLen   = payloadLen;
    _multiOffset     = 6;
    _multiSeqNum     = 1;
    _multiInProgress = true;

    return _responseMsgBuffer;
}

uint8_t* OBDIICanInterfaceRespondent::GetNextConsecutiveFrame() {
    memset(_responseMsgBuffer, 0, ORDINARY_CAN_MSG_SIZE);
    if (!_multiInProgress || _multiOffset >= _multiTotalLen) {
        _multiInProgress = false;
        return _responseMsgBuffer;
    }

    _responseMsgBuffer[0] = static_cast<uint8_t>(0x20 | (_multiSeqNum & 0x0F));
    _multiSeqNum = (_multiSeqNum + 1) & 0x0F;

    uint8_t remain = _multiTotalLen - _multiOffset;
    uint8_t chunk  = (remain > 7) ? 7 : remain;
    memcpy(&_responseMsgBuffer[1], &_multiPayload[_multiOffset], chunk);
    _multiOffset += chunk;

    if (_multiOffset >= _multiTotalLen) {
        _multiInProgress = false;
    }

    return _responseMsgBuffer;
}

bool OBDIICanInterfaceRespondent::IsConnected() {
    return _isConnected;
}

void OBDIICanInterfaceRespondent::SetConnected(bool isConnected) {
    _isConnected = isConnected;
}
