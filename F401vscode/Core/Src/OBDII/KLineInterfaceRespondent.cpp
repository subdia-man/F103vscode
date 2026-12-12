#include "KLineInterfaceRespondent.hpp"

void KLineInterfaceRespondent::Init() {
    _rxQueue.clear();
    _frameLen = 0;
    _echoBytesToIgnore = 0;
    _fastInitPulseDetected = false;
    _fiveBaudInitDetected = false;
    _mode = KLineProtocolMode::Disconnected;

    if (_arbiter && _arbiter->GetActiveEntriesCount() == 0) {
        _arbiter->InitDefault();
    }

    StartUartRxIt();
}

void KLineInterfaceRespondent::StartUartRxIt() {
    HAL_UART_Receive_IT(&huart2, &_rxByteTmp, 1);
}

void KLineInterfaceRespondent::OnUartRxByteFromIsr(uint8_t byte) {
    // 1. Отсеиваем собственное эхо однопроводной шины K-Line
    if (_echoBytesToIgnore > 0) {
        _echoBytesToIgnore--;
        StartUartRxIt();
        return;
    }

    // 2. Если ждём ответный инвертированный байт 0xF7 при 5-Baud Init — кладём сразу в очередь
    if (!_rxQueue.full()) {
        _rxQueue.push(byte);
    }

    StartUartRxIt();
}

void KLineInterfaceRespondent::OnUartErrorFromIsr() {
    // При 5-Baud Init длинный стартовый бит (200 мс LOW) вызывает Framing Error (FE) — просто сбрасываем флаг и перезапускаем приём
    __HAL_UART_CLEAR_OREFLAG(&huart2);
    __HAL_UART_CLEAR_FEFLAG(&huart2);
    StartUartRxIt();
}

void KLineInterfaceRespondent::OnRxPinEdgeFromIsr(bool isHigh) {
    uint32_t now = HAL_GetTick();

    if (!isHigh) {
        // Спад импульса (HIGH -> LOW)
        _fallingEdgeTick = now;
    } else {
        // Фронт импульса (LOW -> HIGH): измеряем длительность удержания линии в 0
        if (_fallingEdgeTick > 0) {
            uint32_t lowDuration = now - _fallingEdgeTick;
            _fallingEdgeTick = 0;

            // Fast Init (ISO 14230-4): импульс 25 мс LOW (допуск 20..32 мс)
            if (lowDuration >= 20 && lowDuration <= 32) {
                _fastInitPulseDetected = true;
            }
            // 5-Baud Init (ISO 9141-2): адрес 0x33 (00110011b) на 5 бод даёт стартовый бит + 2 нуля = ~600 мс LOW (допуск 350..700 мс)
            else if (lowDuration >= 350 && lowDuration <= 700) {
                _fiveBaudInitDetected = true;
            }
        }
    }
}

uint8_t KLineInterfaceRespondent::CalcChecksum(const uint8_t* data, uint8_t len) const {
    uint16_t sum = 0;
    for (uint8_t i = 0; i < len; ++i) {
        sum += data[i];
    }
    return static_cast<uint8_t>(sum & 0xFF);
}

void KLineInterfaceRespondent::SendBytes(const uint8_t* data, uint8_t len) {
    if (!data || len == 0) return;

    // Указываем приёмнику проигнорировать ровно len байт собственного эха
    _echoBytesToIgnore = len;
    HAL_UART_Transmit(&huart2, const_cast<uint8_t*>(data), len, 100);
}

void KLineInterfaceRespondent::SetMode(KLineProtocolMode newMode) {
    if (_mode != newMode) {
        _mode = newMode;
    }
}

void KLineInterfaceRespondent::Step() {
    uint32_t now = HAL_GetTick();

    // 1. Обработка аппаратного 5-Baud Init (ISO 9141-2)
    if (_fiveBaudInitDetected) {
        _fiveBaudInitDetected = false;
        _rxQueue.clear();
        _frameLen = 0;

        // Пауза W1 (по стандарту ISO 9141-2: 60..300 мс после окончания адреса 0x33)
        // С учётом того, что фронт сработал на 600-й мс, а оставшиеся биты 0x33 доходят ещё ~1400 мс, ждём 1460 мс
        HAL_Delay(1460);

        // Отправляем синхробайт 0x55 и ключевые байты 0x08, 0x08
        const uint8_t syncAndKw[3] = { 0x55, 0x08, 0x08 };
        SendBytes(syncAndKw, sizeof(syncAndKw));

        SetMode(KLineProtocolMode::WaitKeyWordInv);
        _lastActivityTick = HAL_GetTick();
        return;
    }

    // 2. Сброс буфера при обнаружении импульса Fast Init (25 мс LOW)
    if (_fastInitPulseDetected) {
        _fastInitPulseDetected = false;
        _rxQueue.clear();
        _frameLen = 0;
        _lastActivityTick = now;
    }

    // 3. Вычитываем накопленные байты из ISR-очереди
    while (!_rxQueue.empty()) {
        uint8_t b = _rxQueue.front();
        _rxQueue.pop();
        _lastByteTick = now;
        _lastActivityTick = now;

        // Если ждём подтверждение ключевого байта (~0x08 = 0xF7) в 5-Baud Init
        if (_mode == KLineProtocolMode::WaitKeyWordInv) {
            if (b == 0xF7) {
                // Пауза W4 (25..50 мс) и отправка инвертированного адреса ~0x33 = 0xCC
                HAL_Delay(30);
                const uint8_t invAddr = 0xCC;
                SendBytes(&invAddr, 1);
                SetMode(KLineProtocolMode::ConnectedIso9141);
            }
            continue;
        }

        if (_frameLen < MAX_FRAME_SIZE) {
            _frameBuf[_frameLen++] = b;
        }
    }

    // 4. Если прошёл межбайтовый таймаут P1/P2 (18 мс тишины) — кадр от сканера завершён
    if (_frameLen > 0 && (now - _lastByteTick) >= INTERBYTE_TIMEOUT_MS) {
        ProcessCompletedFrame(_frameBuf, _frameLen);
        _frameLen = 0;
    }

    // 5. Проверка таймаута сессии P3max (5 секунд тишины от сканера -> разрыв связи)
    if (IsConnected() && (now - _lastActivityTick) >= SESSION_TIMEOUT_MS) {
        SetMode(KLineProtocolMode::Disconnected);
    }
}

void KLineInterfaceRespondent::ProcessCompletedFrame(const uint8_t* frame, uint8_t len) {
    // Минимальный валидный кадр K-Line: [Header(3Б), Service(1Б), Checksum(1Б)] = 5 байт
    if (len < 5) return;

    // Проверка контрольной суммы
    uint8_t expectedCs = CalcChecksum(frame, len - 1);
    if (frame[len - 1] != expectedCs) {
        return;
    }

    // Определяем тип заголовка (KWP2000 с 3-байтовым заголовком 0xC1/0xC2 или ISO 9141-2 с 0x68 0x6A 0xF1)
    uint8_t fmt = frame[0];

    // Запрос StartCommunication KWP2000: [0xC1, 0x33, 0xF1, 0x81, 0x66]
    if (fmt == 0xC1 && len == 5 && frame[3] == 0x81) {
        HandleKwpStartCommunication(frame, len);
        return;
    }

    // Запрос StopCommunication KWP2000: [0xC1, 0x33, 0xF1, 0x82, 0x67]
    if (fmt == 0xC1 && len == 5 && frame[3] == 0x82) {
        HandleKwpStopCommunication();
        return;
    }

    // Стандартный диагностический запрос OBD-II (например, [0xC2, 0x33, 0xF1, 0x01, 0x0C, CS] или [0x68, 0x6A, 0xF1, 0x01, 0x0C, CS])
    if (len >= 6) {
        uint8_t service = frame[3];
        uint8_t pid     = frame[4];

        // Если сканер прислал запрос без предварительного StartCommunication — автоактивируем подходящий режим
        if (!IsConnected()) {
            if (fmt == 0x68) {
                SetMode(KLineProtocolMode::ConnectedIso9141);
            } else {
                SetMode(KLineProtocolMode::ConnectedKwp2000);
            }
        }

        HandleObdDiagnosticRequest(service, pid);
    }
}

void KLineInterfaceRespondent::HandleKwpStartCommunication(const uint8_t* frame, uint8_t len) {
    (void)frame;
    (void)len;

    // Пауза P2min (~25 мс) перед ответом ЭБУ
    HAL_Delay(25);

    // Положительный ответ на StartCommunication (0x81 + 0x40 = 0xC1) + KeyBytes 0xEA, 0x8F
    uint8_t resp[7] = { 0x83, 0xF1, 0x10, 0xC1, 0xEA, 0x8F, 0x00 };
    resp[6] = CalcChecksum(resp, 6);

    SendBytes(resp, sizeof(resp));
    SetMode(KLineProtocolMode::ConnectedKwp2000);
}

void KLineInterfaceRespondent::HandleKwpStopCommunication() {
    HAL_Delay(25);
    uint8_t resp[5] = { 0x81, 0xF1, 0x10, 0xC2, 0x00 };
    resp[4] = CalcChecksum(resp, 4);

    SendBytes(resp, sizeof(resp));
    SetMode(KLineProtocolMode::Disconnected);
}

void KLineInterfaceRespondent::HandleObdDiagnosticRequest(uint8_t service, uint8_t pid) {
    if (!_arbiter) return;

    uint8_t payload[16] = {0};
    uint8_t payloadLen = _arbiter->ProcessRequest(service, pid, payload, sizeof(payload));
    if (payloadLen == 0) {
        return;
    }

    // Пауза P2min (~25 мс) перед ответом
    HAL_Delay(25);

    uint8_t txFrame[24] = {0};
    if (_mode == KLineProtocolMode::ConnectedIso9141) {
        // Формат заголовка ISO 9141-2: [0x48, 0x6B, 0x10, ...payload..., CS]
        txFrame[0] = 0x48;
        txFrame[1] = 0x6B;
        txFrame[2] = 0x10;
    } else {
        // Формат заголовка ISO 14230-4 KWP2000: [0x80 | payloadLen, 0xF1, 0x10, ...payload..., CS]
        txFrame[0] = static_cast<uint8_t>(0x80 | payloadLen);
        txFrame[1] = 0xF1;
        txFrame[2] = 0x10;
    }

    memcpy(&txFrame[3], payload, payloadLen);
    uint8_t frameNoCsLen = 3 + payloadLen;
    txFrame[frameNoCsLen] = CalcChecksum(txFrame, frameNoCsLen);

    SendBytes(txFrame, frameNoCsLen + 1);
}

uint8_t* KLineInterfaceRespondent::RecognizeRequestAndGetResponse(uint8_t* data, uint8_t size) {
    (void)data;
    (void)size;
    return nullptr;
}
