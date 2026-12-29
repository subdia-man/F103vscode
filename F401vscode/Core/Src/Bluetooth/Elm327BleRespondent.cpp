
#include "CDCProtocolTransceiver.hpp"
#include "Elm327BleRespondent.hpp"
#include <cctype>

extern CDCProtocolTransceiver _cdcProtocolTransceiver;

void Elm327BleRespondent::Init() {
    taskENTER_CRITICAL();
    _rxQueue.clear();
    taskEXIT_CRITICAL();

    _cmdLen = 0;
    _cmdOverflow = false;
    _isConnected = false;
    _echoEnabled = true;
    _linefeedEnabled = false;
    _spacesEnabled = true;
    _headersEnabled = false;

    _spamTokens = SPAM_MAX_TOKENS;
    _lastTokenTick = HAL_GetTick();
    _rxOverflowDropped = 0;
    _spamBlockedCount = 0;

    if (_arbiter && _arbiter->GetActiveEntriesCount() == 0) {
        _arbiter->InitDefault();
    }

    StartUartRxIt();
}

void Elm327BleRespondent::StartUartRxIt() {
    HAL_UART_Receive_IT(&huart1, &_rxByteTmp, 1);
}

void Elm327BleRespondent::OnUartRxCompleteFromIsr() {
    UBaseType_t saved = taskENTER_CRITICAL_FROM_ISR();
    if (!_rxQueue.full()) {
        _rxQueue.push(_rxByteTmp);
    } else {
        // Кольцевой буфер полон (флуд) — отбрасываем лишний байт без зависания МК
        _rxOverflowDropped++;
    }
    taskEXIT_CRITICAL_FROM_ISR(saved);

    StartUartRxIt();
}

void Elm327BleRespondent::OnUartErrorFromIsr() {
    __HAL_UART_CLEAR_OREFLAG(&huart1);
    __HAL_UART_CLEAR_FEFLAG(&huart1);
    __HAL_UART_CLEAR_NEFLAG(&huart1);
    __HAL_UART_CLEAR_PEFLAG(&huart1);
    StartUartRxIt();
}

bool Elm327BleRespondent::ConsumeSpamToken(uint32_t nowTick) {
    if (nowTick > _lastTokenTick) {
        float dt = static_cast<float>(nowTick - _lastTokenTick) / 1000.0f;
        _spamTokens += dt * SPAM_REFILL_PER_SEC;
        if (_spamTokens > SPAM_MAX_TOKENS) {
            _spamTokens = SPAM_MAX_TOKENS;
        }
        _lastTokenTick = nowTick;
    }

    if (_spamTokens >= 1.0f) {
        _spamTokens -= 1.0f;
        return true;
    }

    _spamBlockedCount++;
    return false;
}

void Elm327BleRespondent::SendString(const char* str) {
    if (!str) return;
    uint16_t len = static_cast<uint16_t>(strlen(str));
    if (len > 0) {
        // Уменьшаем таймаут до 30 мс, чтобы при сбое линии задача FreeRTOS не зависала
        HAL_UART_Transmit(&huart1, reinterpret_cast<uint8_t*>(const_cast<char*>(str)), len, 30);
    }
}

void Elm327BleRespondent::SendElmPrompt(const char* body) {
    if (body && body[0] != '\0') {
        SendString(body);
    }
    SendString(_linefeedEnabled ? "\r\n\r\n>" : "\r\r>");
}

void Elm327BleRespondent::Step() {
    uint32_t now = HAL_GetTick();
    uint16_t processedThisStep = 0;

    while (processedThisStep < MAX_BYTES_PER_STEP) {
        uint8_t b = 0;
        bool hasByte = false;

        taskENTER_CRITICAL();
        if (!_rxQueue.empty()) {
            b = _rxQueue.front();
            _rxQueue.pop();
            hasByte = true;
        }
        taskEXIT_CRITICAL();

        if (!hasByte) {
            break;
        }
        processedThisStep++;

        // 1. Бинарный кадр ECU Emulator Studio / RF-Bridge (стартовый байт 0xAA)
        if (!_receivingStudioFrame && b == 0xAA) {
            _cmdLen = 0;
            _cmdOverflow = false;
            _receivingStudioFrame = true;
            _studioBinLen = 0;
        }

        if (_receivingStudioFrame) {
            _lastStudioByteTick = now;
            if (_studioBinLen < sizeof(_studioBinBuf)) {
                _studioBinBuf[_studioBinLen++] = b;
            }

            uint8_t expectedLen = 64;
            if (_studioBinLen >= 2 && _studioBinBuf[0] == 0xAA) {
                uint8_t cmd = _studioBinBuf[1];
                if (cmd == 0xFF || cmd == 0xB1) {
                    expectedLen = 3;
                } else if (cmd == 0x00) {
                    expectedLen = (_studioBinLen >= 3 && _studioBinBuf[2] == 0x06) ? 3 : 64;
                } else if (cmd == 0xBB) {
                    expectedLen = (_studioBinLen >= 3 && _studioBinBuf[2] == 0x06) ? 3 : 6;
                } else if (cmd == 0xB2 || cmd == 0xB3) {
                    expectedLen = 5;
                } else if (cmd == 0xCC) {
                    expectedLen = 8;
                }
            }

            if (_studioBinLen >= expectedLen) {
                _cdcProtocolTransceiver.PushToRxQueueFromUart(_studioBinBuf, _studioBinLen);
                _receivingStudioFrame = false;
                _studioBinLen = 0;
            }
            continue;
        }

        // 2. Текстовый протокол ELM327 (CarScanner / Torque / Web-шлюз)
        char ch = static_cast<char>(b);

        if (ch == '\n') {
            continue;
        }

        // Если строка превысила буфер (флуд длинным мусором) — молча ждём \r без отправки эха
        if (_cmdOverflow) {
            if (ch == '\r') {
                _cmdOverflow = false;
                _cmdLen = 0;
                SendElmPrompt("BUFFER FULL");
            }
            continue;
        }

        bool isBgPollCmd = (_cmdLen == 0 && ch == '~') || (_cmdLen > 0 && _cmdBuf[0] == '~');
        if (_echoEnabled && !isBgPollCmd) {
            char echoStr[2] = { ch, '\0' };
            SendString(echoStr);
        }

        if (ch == '\r') {
            _cmdBuf[_cmdLen] = '\0';
            if (_cmdLen > 0) {
                if (_cmdBuf[0] == '~') {
                    // Внутренний поллинг телеметрии от ESP32 (не ограничивается внешним антиспамом)
                    ProcessCommandLine(_cmdBuf + 1, true);
                } else {
                    _lastActivityTick = now;
                    _isConnected = true;
                    ProcessCommandLine(_cmdBuf, false);
                }
            } else {
                SendElmPrompt("");
            }
            _cmdLen = 0;
        } else {
            if (_cmdLen < CMD_BUF_SIZE - 1) {
                _cmdBuf[_cmdLen++] = ch;
            } else {
                // Защита от переполнения буфера длинной мусорной строкой
                _cmdOverflow = true;
            }
        }
    }

    // Страховка: сброс незавершённого бинарного кадра Studio при обрыве пакета (> 150 мс тишины)
    if (_receivingStudioFrame && (now - _lastStudioByteTick) >= 150) {
        _receivingStudioFrame = false;
        _studioBinLen = 0;
    }

    // Проверка таймаута отключения мобильного приложения
    if (_isConnected && (now - _lastActivityTick) >= SESSION_TIMEOUT_MS) {
        _isConnected = false;
    }
}

void Elm327BleRespondent::ProcessCommandLine(char* line, bool isInternalPoll) {
    char clean[CMD_BUF_SIZE];
    uint8_t j = 0;
    for (uint8_t i = 0; line[i] != '\0' && j < CMD_BUF_SIZE - 1; ++i) {
        if (line[i] != ' ' && line[i] != '\t') {
            clean[j++] = static_cast<char>(toupper(static_cast<unsigned char>(line[i])));
        }
    }
    clean[j] = '\0';

    if (j == 0) {
        SendElmPrompt("");
        return;
    }

    // Проверка антиспама только для внешних команд (BLE / Wi-Fi / Web-гость)
    if (!isInternalPoll && !ConsumeSpamToken(HAL_GetTick())) {
        SendElmPrompt("BUSY");
        return;
    }

    if (clean[0] == 'A' && clean[1] == 'T') {
        HandleAtCommand(clean + 2);
    } else {
        HandleObdHexCommand(clean);
    }
}

void Elm327BleRespondent::HandleAtCommand(const char* cmd) {
    if (strcmp(cmd, "Z") == 0 || strcmp(cmd, "WS") == 0) {
        _echoEnabled = true;
        _linefeedEnabled = false;
        _spacesEnabled = true;
        _headersEnabled = false;
        SendElmPrompt("ELM327 v1.5");
    } else if (strcmp(cmd, "I") == 0) {
        SendElmPrompt("ELM327 v1.5");
    } else if (strcmp(cmd, "@1") == 0) {
        SendElmPrompt("OBDII to RS232 Interpreter");
    } else if (strcmp(cmd, "@2") == 0) {
        SendElmPrompt("ECU_EMU");
    } else if (strcmp(cmd, "E0") == 0) {
        _echoEnabled = false;
        SendElmPrompt("OK");
    } else if (strcmp(cmd, "E1") == 0) {
        _echoEnabled = true;
        SendElmPrompt("OK");
    } else if (strcmp(cmd, "L0") == 0) {
        _linefeedEnabled = false;
        SendElmPrompt("OK");
    } else if (strcmp(cmd, "L1") == 0) {
        _linefeedEnabled = true;
        SendElmPrompt("OK");
    } else if (strcmp(cmd, "S0") == 0) {
        _spacesEnabled = false;
        SendElmPrompt("OK");
    } else if (strcmp(cmd, "S1") == 0) {
        _spacesEnabled = true;
        SendElmPrompt("OK");
    } else if (strcmp(cmd, "H0") == 0) {
        _headersEnabled = false;
        SendElmPrompt("OK");
    } else if (strcmp(cmd, "H1") == 0) {
        _headersEnabled = true;
        SendElmPrompt("OK");
    } else if (strcmp(cmd, "DP") == 0) {
        SendElmPrompt("AUTO, ISO 15765-4 (CAN 11/500)");
    } else if (strcmp(cmd, "DPN") == 0) {
        SendElmPrompt("A6");
    } else if (strcmp(cmd, "RV") == 0) {
        SendElmPrompt("12.6V");
    } else if (strcmp(cmd, "PC") == 0) {
        // Protocol Close — приложение закрывает соединение
        SendElmPrompt("OK");
        _isConnected = false;
    } else {
        // Все остальные стандартные команды настройки (SP0, AT1, AT2, STxx, CAF0/1) подтверждаем "OK"
        SendElmPrompt("OK");
    }
}

int8_t Elm327BleRespondent::HexCharToNibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

uint8_t Elm327BleRespondent::ParseHexBytes(const char* str, uint8_t* outBytes, uint8_t maxBytes) {
    uint8_t count = 0;
    for (uint8_t i = 0; str[i] != '\0' && str[i + 1] != '\0' && count < maxBytes; i += 2) {
        int8_t hi = HexCharToNibble(str[i]);
        int8_t lo = HexCharToNibble(str[i + 1]);
        if (hi < 0 || lo < 0) {
            return 0;
        }
        outBytes[count++] = static_cast<uint8_t>((hi << 4) | lo);
    }
    return count;
}

void Elm327BleRespondent::HandleObdHexCommand(const char* cmd) {
    if (!_arbiter) {
        SendElmPrompt("NO DATA");
        return;
    }

    uint8_t reqBytes[8] = {0};
    uint8_t reqLen = ParseHexBytes(cmd, reqBytes, sizeof(reqBytes));
    if (reqLen < 2) {
        SendElmPrompt("?");
        return;
    }

    uint8_t service  = reqBytes[0];
    uint8_t pid      = reqBytes[1];
    uint8_t subParam = (reqLen >= 3) ? reqBytes[2] : 0x00;

    uint8_t payload[40] = {0};
    uint8_t payloadLen = _arbiter->ProcessRequest(service, pid, payload, sizeof(payload), subParam);

    if (payloadLen == 0) {
        SendElmPrompt("NO DATA");
        return;
    }

    // Формируем ASCII-строку ответа (Single Frame или многокадровый ISO-TP для ATH0/ATH1)
    char respStr[192] = {0};
    uint16_t pos = 0;

    if (payloadLen <= 7) {
        if (_headersEnabled) {
            pos += snprintf(respStr + pos, sizeof(respStr) - pos, _spacesEnabled ? "7E8 %02X " : "7E8%02X", payloadLen);
        }
        for (uint8_t i = 0; i < payloadLen && pos < sizeof(respStr) - 4; ++i) {
            pos += snprintf(respStr + pos, sizeof(respStr) - pos,
                            (_spacesEnabled && i + 1 < payloadLen) ? "%02X " : "%02X", payload[i]);
        }
    } else {
        if (!_headersEnabled) {
            // Формат ATH0: строка длины (3 HEX-символа) + строки "0: ...", "1: ...", "2: ..."
            pos += snprintf(respStr + pos, sizeof(respStr) - pos, "%03X\r", payloadLen);

            // Кадр 0: первые 6 байт
            pos += snprintf(respStr + pos, sizeof(respStr) - pos, _spacesEnabled ? "0: " : "0:");
            for (uint8_t i = 0; i < 6 && i < payloadLen; ++i) {
                pos += snprintf(respStr + pos, sizeof(respStr) - pos,
                                (_spacesEnabled && i + 1 < 6) ? "%02X " : "%02X", payload[i]);
            }

            // Кадры 1, 2, ...: по 7 байт
            uint8_t offset = 6;
            uint8_t frameIdx = 1;
            while (offset < payloadLen && pos < sizeof(respStr) - 32) {
                pos += snprintf(respStr + pos, sizeof(respStr) - pos, _spacesEnabled ? "\r%X: " : "\r%X:", frameIdx & 0x0F);
                uint8_t chunk = (payloadLen - offset > 7) ? 7 : (payloadLen - offset);
                for (uint8_t i = 0; i < chunk; ++i) {
                    pos += snprintf(respStr + pos, sizeof(respStr) - pos,
                                    (_spacesEnabled && i + 1 < chunk) ? "%02X " : "%02X", payload[offset + i]);
                }
                offset += chunk;
                frameIdx++;
            }
        } else {
            // Формат ATH1: настоящие 8-байтовые CAN ISO-TP кадры (7E8 10 LL ... / 7E8 21 ... / 7E8 22 ...)
            uint8_t pciHi = static_cast<uint8_t>(0x10 | ((payloadLen >> 8) & 0x0F));
            uint8_t pciLo = static_cast<uint8_t>(payloadLen & 0xFF);
            pos += snprintf(respStr + pos, sizeof(respStr) - pos,
                            _spacesEnabled ? "7E8 %02X %02X " : "7E8%02X%02X", pciHi, pciLo);

            for (uint8_t i = 0; i < 6 && i < payloadLen; ++i) {
                pos += snprintf(respStr + pos, sizeof(respStr) - pos,
                                (_spacesEnabled && i + 1 < 6) ? "%02X " : "%02X", payload[i]);
            }

            uint8_t offset = 6;
            uint8_t seq = 1;
            while (offset < payloadLen && pos < sizeof(respStr) - 32) {
                uint8_t cfPci = static_cast<uint8_t>(0x20 | (seq & 0x0F));
                pos += snprintf(respStr + pos, sizeof(respStr) - pos,
                                _spacesEnabled ? "\r7E8 %02X " : "\r7E8%02X", cfPci);

                uint8_t chunk = (payloadLen - offset > 7) ? 7 : (payloadLen - offset);
                for (uint8_t i = 0; i < chunk; ++i) {
                    pos += snprintf(respStr + pos, sizeof(respStr) - pos,
                                    (_spacesEnabled && i + 1 < chunk) ? "%02X " : "%02X", payload[offset + i]);
                }
                offset += chunk;
                seq++;
            }
        }
    }

    SendElmPrompt(respStr);
}

uint8_t* Elm327BleRespondent::RecognizeRequestAndGetResponse(uint8_t* data, uint8_t size) {
    (void)data;
    (void)size;
    return nullptr;
}