#include "ObdIIProtocolArbiter.hpp"

// 64-точечная таблица (1 - cos(2*pi*i/64)) / 2, масштабированная в [0 .. 1000] (лежит во Flash, 0 байт RAM)
static const uint16_t kWaveLut64[64] = {
       0,    2,   10,   22,   38,   59,   84,  113,
     146,  183,  222,  264,  309,  355,  402,  451,
     500,  549,  598,  645,  691,  736,  778,  817,
     854,  887,  916,  941,  962,  978,  990,  998,
    1000,  998,  990,  978,  962,  941,  916,  887,
     854,  817,  778,  736,  691,  645,  598,  549,
     500,  451,  402,  355,  309,  264,  222,  183,
     146,  113,   84,   59,   38,   22,   10,    2
};

void ObdIIProtocolArbiter::ClearAllPids() {
    for (uint8_t i = 0; i < OBD_ARBITER_MAX_ACTIVE_PIDS; ++i) {
        _entries[i] = ArbiterPidEntry{};
    }
    ClearAllDtcs();
    ClearFreezeFrame();
    ClearService05();
    ClearPendingDtcs();
    ClearPermanentDtcs();
    ClearService06();
    _s09 = ArbiterService09Data{};
    _entriesCount = 0;
}

const ArbiterPidEntry* ObdIIProtocolArbiter::FindPid(uint8_t service, uint8_t pid) const {
    for (uint8_t i = 0; i < _entriesCount; ++i) {
        if (_entries[i].service == service && _entries[i].pid == pid) {
            return &_entries[i];
        }
    }
    return nullptr;
}

void ObdIIProtocolArbiter::SetPidEntry(uint8_t service, uint8_t pid, uint8_t dataLen, PidDynamicMode mode,
                                       uint32_t minVal, uint32_t maxVal, uint16_t periodMs) {
    if (dataLen < 1) dataLen = 1;
    if (dataLen > 4) dataLen = 4;

    for (uint8_t i = 0; i < _entriesCount; ++i) {
        if (_entries[i].service == service && _entries[i].pid == pid) {
            _entries[i].dataLen  = dataLen;
            _entries[i].dynMode  = mode;
            _entries[i].value    = minVal;
            _entries[i].minValue = minVal;
            _entries[i].maxValue = maxVal;
            _entries[i].periodMs = periodMs;
            return;
        }
    }

    if (_entriesCount < OBD_ARBITER_MAX_ACTIVE_PIDS) {
        _entries[_entriesCount].service  = service;
        _entries[_entriesCount].pid      = pid;
        _entries[_entriesCount].dataLen  = dataLen;
        _entries[_entriesCount].dynMode  = mode;
        _entries[_entriesCount].value    = minVal;
        _entries[_entriesCount].minValue = minVal;
        _entries[_entriesCount].maxValue = maxVal;
        _entries[_entriesCount].periodMs = periodMs;
        _entriesCount++;
    }
}

void ObdIIProtocolArbiter::InitDefault() {
    ClearAllPids();
    _activeUid = 0;
    _activeMakeCode = 0x02;
    strcpy(_activeModel, "Default");
    _dynamicStartTick = HAL_GetTick();
    _dynamicPauseTick = 0;

    SetPidEntry(SHOW_CURRENT_DATA, ENGINE_COOLANT_TEMPERATURE, 1, PidDynamicMode::Static, 130, 130, 0);
    SetPidEntry(SHOW_CURRENT_DATA, ENGINE_SPEED_RPM, 2, PidDynamicMode::Static, (255U << 8) | 44U, (255U << 8) | 44U, 0);
    SetPidEntry(SHOW_CURRENT_DATA, VEHICLE_SPEED, 1, PidDynamicMode::Static, 120, 120, 0);
    SetPidEntry(SHOW_CURRENT_DATA, INTAKE_AIR_TEMPERATURE, 1, PidDynamicMode::Static, 60, 60, 0);
}

bool ObdIIProtocolArbiter::HasDynamicPids() const {
    for (uint8_t i = 0; i < _entriesCount; ++i) {
        if (_entries[i].dynMode != PidDynamicMode::Static) {
            return true;
        }
    }
    return false;
}

uint32_t ObdIIProtocolArbiter::ComputeInterpolatedValue(const ArbiterPidEntry& entry, uint32_t elapsedMs) const {
    if (entry.dynMode == PidDynamicMode::Static || entry.periodMs < 100) {
        return entry.minValue;
    }

    uint32_t period = entry.periodMs;
    uint32_t posInPeriod = elapsedMs % period; // 0 .. period - 1
    uint32_t ratio1000 = 0;                    // Коэффициент 0 .. 1000

    switch (entry.dynMode) {
        case PidDynamicMode::Sweep: {
            uint32_t half = period / 2;
            if (half == 0) half = 1;
            if (posInPeriod < half) {
                ratio1000 = (posInPeriod * 1000U) / half;
            } else {
                ratio1000 = ((period - posInPeriod) * 1000U) / half;
            }
        } break;

        case PidDynamicMode::Ramp: {
            ratio1000 = (posInPeriod * 1000U) / period;
        } break;

        case PidDynamicMode::Wave: {
            uint8_t lutIdx = static_cast<uint8_t>((posInPeriod * 64U) / period) & 0x3F;
            ratio1000 = kWaveLut64[lutIdx];
        } break;

        default:
            return entry.minValue;
    }

    if (entry.maxValue >= entry.minValue) {
        uint64_t diff = static_cast<uint64_t>(entry.maxValue - entry.minValue);
        return entry.minValue + static_cast<uint32_t>((diff * ratio1000 + 500U) / 1000U);
    } else {
        uint64_t diff = static_cast<uint64_t>(entry.minValue - entry.maxValue);
        return entry.minValue - static_cast<uint32_t>((diff * ratio1000 + 500U) / 1000U);
    }
}

void ObdIIProtocolArbiter::UpdateDynamicValues(uint32_t nowMs) {
    if (!_dynamicEnabled || _entriesCount == 0) {
        return;
    }

    uint32_t elapsed = nowMs - _dynamicStartTick;
    for (uint8_t i = 0; i < _entriesCount; ++i) {
        if (_entries[i].dynMode != PidDynamicMode::Static) {
            _entries[i].value = ComputeInterpolatedValue(_entries[i], elapsed);
        }
    }
}

bool ObdIIProtocolArbiter::LoadConfigFromStorage(NoFsStorage& storage, uint32_t uid) {
    if (uid == 0 || !storage.IsInit()) {
        return false;
    }

    uint16_t fileSize = storage.StartNewCfgRead(uid);
    if (fileSize < 11 || fileSize > OBD_ARBITER_MAX_BIN_SIZE) {
        return false;
    }

    uint8_t binBuf[OBD_ARBITER_MAX_BIN_SIZE];
    if (storage.ReadCfgRecordNextPart(binBuf, fileSize) != RES_OK) {
        return false;
    }

    uint8_t makeCode     = binBuf[0];
    uint8_t rawServiceId = binBuf[9];
    uint8_t pidCount     = binBuf[10];

    bool isDynamicV2  = (rawServiceId & 0x80) != 0;
    uint8_t serviceId = rawServiceId & 0x7F;

    ClearAllPids();
    _activeUid = uid;
    _activeMakeCode = makeCode;
    _dynamicStartTick = HAL_GetTick();
    _dynamicPauseTick = 0;
    _dynamicEnabled = true;

    memcpy(_activeModel, &binBuf[1], CAR_MODEL_NAME_SIZE);
    _activeModel[CAR_MODEL_NAME_SIZE] = '\0';
    for (int i = CAR_MODEL_NAME_SIZE - 1; i >= 0; --i) {
        if (_activeModel[i] == ' ') _activeModel[i] = '\0';
        else break;
    }

    uint16_t offset = 11;
    for (uint8_t i = 0; i < pidCount; ++i) {
        if (offset + 3 > fileSize) break;

        uint16_t pidNum = (static_cast<uint16_t>(binBuf[offset]) << 8) | binBuf[offset + 1];
        uint8_t  len    = binBuf[offset + 2];
        offset += 3;

        if (len < 1 || len > 6) break;

        if (!isDynamicV2) {
            // Формат V1 (Static)
            if (offset + len > fileSize) break;
            uint32_t val = 0;
            for (uint8_t b = 0; b < len; ++b) {
                val = (val << 8) | binBuf[offset + b];
            }
            offset += len;

            if (pidNum <= 0xFF) {
                SetPidEntry(serviceId, static_cast<uint8_t>(pidNum), len, PidDynamicMode::Static, val, val, 0);
            }
        } else {
            // Формат V2 (Dynamic): [Mode(1Б), MinVal(len Б), MaxVal(len Б), PeriodMs(2Б)]
            uint16_t tailLen = 1 + (len * 2) + 2;
            if (offset + tailLen > fileSize) break;

            uint8_t modeRaw = binBuf[offset];
            PidDynamicMode mode = (modeRaw <= 3) ? static_cast<PidDynamicMode>(modeRaw) : PidDynamicMode::Static;

            uint32_t minVal = 0;
            for (uint8_t b = 0; b < len; ++b) {
                minVal = (minVal << 8) | binBuf[offset + 1 + b];
            }

            uint32_t maxVal = 0;
            for (uint8_t b = 0; b < len; ++b) {
                maxVal = (maxVal << 8) | binBuf[offset + 1 + len + b];
            }

            uint16_t periodMs = (static_cast<uint16_t>(binBuf[offset + 1 + len * 2]) << 8) |
                                 binBuf[offset + 2 + len * 2];
            offset += tailLen;

            if (pidNum <= 0xFF) {
                SetPidEntry(serviceId, static_cast<uint8_t>(pidNum), len, mode, minVal, maxVal, periodMs);
            }
        }
    }

     // Читаем опциональный хвостовой блок Service 03 (коды ошибок DTC): [0x03, Count, DTC1_BE(2Б), ...]
    if (offset + 2 <= fileSize && binBuf[offset] == 0x03) {
        uint8_t count = binBuf[offset + 1];
        offset += 2;
        if (count > OBD_ARBITER_MAX_DTCS) count = OBD_ARBITER_MAX_DTCS;

        for (uint8_t d = 0; d < count; ++d) {
            if (offset + 2 > fileSize) break;
            uint16_t code = (static_cast<uint16_t>(binBuf[offset]) << 8) | binBuf[offset + 1];
            offset += 2;
            AddDtc(code);
        }
    }

    // Читаем опциональный хвостовой блок Service 09 (Vehicle Information):
    // [0x09, Count, ...[PID_BE(2Б), Len(1Б), Data(Len Б)]...]
    if (offset + 2 <= fileSize && binBuf[offset] == 0x09) {
        uint8_t s09Count = binBuf[offset + 1];
        offset += 2;

        for (uint8_t i = 0; i < s09Count; ++i) {
            if (offset + 3 > fileSize) break;

            uint16_t pidNum = (static_cast<uint16_t>(binBuf[offset]) << 8) | binBuf[offset + 1];
            uint8_t  len    = binBuf[offset + 2];
            offset += 3;

            if (offset + len > fileSize) break;

            if (pidNum == 0x02 && len == 17) {
                memcpy(_s09.vin, &binBuf[offset], 17);
                _s09.hasVin = true;
            } else if (pidNum == 0x04 && len == 16) {
                memcpy(_s09.calid, &binBuf[offset], 16);
                _s09.hasCalid = true;
            } else if (pidNum == 0x06 && len == 4) {
                memcpy(_s09.cvn, &binBuf[offset], 4);
                _s09.hasCvn = true;
            } else if (pidNum == 0x0A && len == 20) {
                memcpy(_s09.ecuName, &binBuf[offset], 20);
                _s09.hasEcuName = true;
            }

            offset += len;
        }
    }

    // Читаем опциональный хвостовой блок Service 02 (Freeze Frame):
    // [0x02, Count, ...[PID_BE(2Б), Len(1Б), Value(Len Б BE)]...]
    if (offset + 2 <= fileSize && binBuf[offset] == 0x02) {
        uint8_t ffCount = binBuf[offset + 1];
        offset += 2;

        for (uint8_t i = 0; i < ffCount; ++i) {
            if (offset + 3 > fileSize) break;

            uint16_t pidNum = (static_cast<uint16_t>(binBuf[offset]) << 8) | binBuf[offset + 1];
            uint8_t  len    = binBuf[offset + 2];
            offset += 3;

            if (offset + len > fileSize || len < 1 || len > 4) break;

            uint32_t val = 0;
            for (uint8_t b = 0; b < len; ++b) {
                val = (val << 8) | binBuf[offset + b];
            }
            offset += len;

            if (pidNum == 0x02 && len == 2) {
                _ff.triggerDtc = static_cast<uint16_t>(val & 0xFFFF);
                _ff.hasData = true;
            } else if (pidNum <= 0xFF && _ff.entriesCount < OBD_ARBITER_MAX_FF_PIDS) {
                _ff.entries[_ff.entriesCount].pid     = static_cast<uint8_t>(pidNum);
                _ff.entries[_ff.entriesCount].dataLen = len;
                _ff.entries[_ff.entriesCount].value   = val;
                _ff.entriesCount++;
                _ff.hasData = true;
            }
        }
    }

    // Читаем опциональный хвостовой блок Service 05 (O2 Sensor Monitoring):
    // [0x05, Count, ...[SensorID(1Б), TID(1Б), RawVal(1Б)]...]
    if (offset + 2 <= fileSize && binBuf[offset] == 0x05) {
        uint8_t s05Count = binBuf[offset + 1];
        offset += 2;

        for (uint8_t i = 0; i < s05Count; ++i) {
            if (offset + 3 > fileSize) break;

            uint8_t sensorId = binBuf[offset];
            uint8_t tid      = binBuf[offset + 1];
            uint8_t val      = binBuf[offset + 2];
            offset += 3;

            if (_s05Count < OBD_ARBITER_MAX_S05_ENTRIES) {
                _s05Entries[_s05Count].sensorId = sensorId;
                _s05Entries[_s05Count].tid      = tid;
                _s05Entries[_s05Count].value    = val;
                _s05Count++;
            }
        }
    }
    // Читаем опциональный хвостовой блок Service 07 (Pending DTC): [0x07, Count, DTC1_BE(2Б), ...]
    if (offset + 2 <= fileSize && binBuf[offset] == 0x07) {
        uint8_t pCount = binBuf[offset + 1];
        offset += 2;
        if (pCount > OBD_ARBITER_MAX_DTCS) pCount = OBD_ARBITER_MAX_DTCS;

        for (uint8_t d = 0; d < pCount; ++d) {
            if (offset + 2 > fileSize) break;
            uint16_t code = (static_cast<uint16_t>(binBuf[offset]) << 8) | binBuf[offset + 1];
            offset += 2;
            AddPendingDtc(code);
        }
    }

    // Читаем опциональный хвостовой блок Service 0A (Permanent DTC): [0x0A, Count, DTC1_BE(2Б), ...]
    if (offset + 2 <= fileSize && binBuf[offset] == 0x0A) {
        uint8_t permCount = binBuf[offset + 1];
        offset += 2;
        if (permCount > OBD_ARBITER_MAX_DTCS) permCount = OBD_ARBITER_MAX_DTCS;

        for (uint8_t d = 0; d < permCount; ++d) {
            if (offset + 2 > fileSize) break;
            uint16_t code = (static_cast<uint16_t>(binBuf[offset]) << 8) | binBuf[offset + 1];
            offset += 2;
            AddPermanentDtc(code);
        }
    }

    // Читаем опциональный хвостовой блок Service 06 (On-Board Monitoring Test Results):
    // [0x06, Count, ...[MID(1Б), TID(1Б), UASID(1Б), Val(2Б BE), Min(2Б BE), Max(2Б BE)]...]
    if (offset + 2 <= fileSize && binBuf[offset] == 0x06) {
        uint8_t s06Count = binBuf[offset + 1];
        offset += 2;

        for (uint8_t i = 0; i < s06Count; ++i) {
            if (offset + 9 > fileSize) break;

            if (_s06Count < OBD_ARBITER_MAX_S06_TESTS) {
                _s06Tests[_s06Count].mid   = binBuf[offset];
                _s06Tests[_s06Count].tid   = binBuf[offset + 1];
                _s06Tests[_s06Count].uasid = binBuf[offset + 2];
                _s06Tests[_s06Count].val   = (static_cast<uint16_t>(binBuf[offset + 3]) << 8) | binBuf[offset + 4];
                _s06Tests[_s06Count].min   = (static_cast<uint16_t>(binBuf[offset + 5]) << 8) | binBuf[offset + 6];
                _s06Tests[_s06Count].max   = (static_cast<uint16_t>(binBuf[offset + 7]) << 8) | binBuf[offset + 8];
                _s06Count++;
            }
            offset += 9;
        }
    }

    return true;
}

bool ObdIIProtocolArbiter::UpdateActivePidRawValue(uint8_t idx, uint32_t newRawValue) {
    if (idx >= _entriesCount) return false;
    // При ручном редактировании с клавиатуры переводим конкретный PID в статический режим с новым значением
    _entries[idx].dynMode  = PidDynamicMode::Static;
    _entries[idx].value    = newRawValue;
    _entries[idx].minValue = newRawValue;
    _entries[idx].maxValue = newRawValue;
    _entries[idx].periodMs = 0;
    return true;
}

bool ObdIIProtocolArbiter::SaveConfigToStorage(NoFsStorage& storage) {
    if (_activeUid == 0 || !storage.IsInit() || _entriesCount == 0) {
        return false;
    }

    uint8_t binBuf[OBD_ARBITER_MAX_BIN_SIZE];
    memset(binBuf, 0, sizeof(binBuf));

    bool hasDyn = HasDynamicPids();

    binBuf[0] = _activeMakeCode;
    memset(&binBuf[1], ' ', CAR_MODEL_NAME_SIZE);
    size_t modelLen = strlen(_activeModel);
    if (modelLen > CAR_MODEL_NAME_SIZE) modelLen = CAR_MODEL_NAME_SIZE;
    memcpy(&binBuf[1], _activeModel, modelLen);

    binBuf[9]  = hasDyn ? (_entries[0].service | 0x80) : _entries[0].service;
    binBuf[10] = _entriesCount;

    uint16_t offset = 11;
    for (uint8_t i = 0; i < _entriesCount; ++i) {
        uint8_t len = _entries[i].dataLen;
        uint16_t entryBytes = hasDyn ? (6 + len * 2) : (3 + len);
        if (offset + entryBytes > OBD_ARBITER_MAX_BIN_SIZE) break;

        binBuf[offset]     = 0x00;
        binBuf[offset + 1] = _entries[i].pid;
        binBuf[offset + 2] = len;

        if (!hasDyn) {
            offset += 3;
            for (uint8_t b = 0; b < len; ++b) {
                uint8_t shift = (len - 1 - b) * 8;
                binBuf[offset + b] = static_cast<uint8_t>((_entries[i].value >> shift) & 0xFF);
            }
            offset += len;
        } else {
            binBuf[offset + 3] = static_cast<uint8_t>(_entries[i].dynMode);
            for (uint8_t b = 0; b < len; ++b) {
                uint8_t shift = (len - 1 - b) * 8;
                binBuf[offset + 4 + b] = static_cast<uint8_t>((_entries[i].minValue >> shift) & 0xFF);
                binBuf[offset + 4 + len + b] = static_cast<uint8_t>((_entries[i].maxValue >> shift) & 0xFF);
            }
            binBuf[offset + 4 + len * 2] = static_cast<uint8_t>((_entries[i].periodMs >> 8) & 0xFF);
            binBuf[offset + 5 + len * 2] = static_cast<uint8_t>(_entries[i].periodMs & 0xFF);
            offset += entryBytes;
        }
    }

    if (_dtcCount > 0 && (offset + 2 + _dtcCount * 2) <= OBD_ARBITER_MAX_BIN_SIZE) {
        binBuf[offset]     = 0x03;
        binBuf[offset + 1] = _dtcCount;
        offset += 2;
        for (uint8_t d = 0; d < _dtcCount; ++d) {
            binBuf[offset]     = static_cast<uint8_t>((_dtcs[d] >> 8) & 0xFF);
            binBuf[offset + 1] = static_cast<uint8_t>(_dtcs[d] & 0xFF);
            offset += 2;
        }
    }

    uint8_t s09Count = (_s09.hasVin ? 1 : 0) +
                       (_s09.hasCalid ? 1 : 0) +
                       (_s09.hasCvn ? 1 : 0) +
                       (_s09.hasEcuName ? 1 : 0);
    //Сохранение блока сервиса 09 во флэш
    if (s09Count > 0) {
        uint16_t s09Bytes = 2 +
            (_s09.hasVin ? (3 + 17) : 0) +
            (_s09.hasCalid ? (3 + 16) : 0) +
            (_s09.hasCvn ? (3 + 4) : 0) +
            (_s09.hasEcuName ? (3 + 20) : 0);

        if (offset + s09Bytes <= OBD_ARBITER_MAX_BIN_SIZE) {
            binBuf[offset]     = 0x09;
            binBuf[offset + 1] = s09Count;
            offset += 2;

            auto writeS09Item = [&](uint8_t pid, const uint8_t* data, uint8_t len) {
                binBuf[offset]     = 0x00;
                binBuf[offset + 1] = pid;
                binBuf[offset + 2] = len;
                memcpy(&binBuf[offset + 3], data, len);
                offset += 3 + len;
            };

            if (_s09.hasVin)     writeS09Item(0x02, _s09.vin, 17);
            if (_s09.hasCalid)   writeS09Item(0x04, _s09.calid, 16);
            if (_s09.hasCvn)     writeS09Item(0x06, _s09.cvn, 4);
            if (_s09.hasEcuName) writeS09Item(0x0A, _s09.ecuName, 20);
        }
    }
    //Сохранение блока сервиса 02 во флэш
    if (_ff.hasData && (_ff.triggerDtc != 0 || _ff.entriesCount > 0)) {
        uint8_t ffTotalCount = 1 + _ff.entriesCount; // PID 0x02 (DTC) + сохранённые PID
        uint16_t ffBytes = 2 + 5; // [0x02, Count] + [0x00, 0x02, 0x02, DTC_Hi, DTC_Lo]
        for (uint8_t i = 0; i < _ff.entriesCount; ++i) {
            ffBytes += 3 + _ff.entries[i].dataLen;
        }

        if (offset + ffBytes <= OBD_ARBITER_MAX_BIN_SIZE) {
            binBuf[offset]     = 0x02;
            binBuf[offset + 1] = ffTotalCount;
            offset += 2;

            // Записываем PID 0x0002 (код DTC стоп-кадра)
            binBuf[offset]     = 0x00;
            binBuf[offset + 1] = 0x02;
            binBuf[offset + 2] = 0x02;
            binBuf[offset + 3] = static_cast<uint8_t>((_ff.triggerDtc >> 8) & 0xFF);
            binBuf[offset + 4] = static_cast<uint8_t>(_ff.triggerDtc & 0xFF);
            offset += 5;

            // Записываем остальные замороженные PID
            for (uint8_t i = 0; i < _ff.entriesCount; ++i) {
                uint8_t len = _ff.entries[i].dataLen;
                binBuf[offset]     = 0x00;
                binBuf[offset + 1] = _ff.entries[i].pid;
                binBuf[offset + 2] = len;
                for (uint8_t b = 0; b < len; ++b) {
                    uint8_t shift = (len - 1 - b) * 8;
                    binBuf[offset + 3 + b] = static_cast<uint8_t>((_ff.entries[i].value >> shift) & 0xFF);
                }
                offset += 3 + len;
            }
        }
    }

    //Сохранение блока сервиса 05 во флэш
    if (_s05Count > 0) {
        uint16_t s05Bytes = 2 + (_s05Count * 3);
        if (offset + s05Bytes <= OBD_ARBITER_MAX_BIN_SIZE) {
            binBuf[offset]     = 0x05;
            binBuf[offset + 1] = _s05Count;
            offset += 2;

            for (uint8_t i = 0; i < _s05Count; ++i) {
                binBuf[offset]     = _s05Entries[i].sensorId;
                binBuf[offset + 1] = _s05Entries[i].tid;
                binBuf[offset + 2] = _s05Entries[i].value;
                offset += 3;
            }
        }
    }
    //Сохранение блока сервиса 07 во флэш
    if (_pendingDtcCount > 0 && (offset + 2 + _pendingDtcCount * 2) <= OBD_ARBITER_MAX_BIN_SIZE) {
        binBuf[offset]     = 0x07;
        binBuf[offset + 1] = _pendingDtcCount;
        offset += 2;
        for (uint8_t d = 0; d < _pendingDtcCount; ++d) {
            binBuf[offset]     = static_cast<uint8_t>((_pendingDtcs[d] >> 8) & 0xFF);
            binBuf[offset + 1] = static_cast<uint8_t>(_pendingDtcs[d] & 0xFF);
            offset += 2;
        }
    }
    //Сохранение блока сервиса 0A во флэш
    if (_permanentDtcCount > 0 && (offset + 2 + _permanentDtcCount * 2) <= OBD_ARBITER_MAX_BIN_SIZE) {
        binBuf[offset]     = 0x0A;
        binBuf[offset + 1] = _permanentDtcCount;
        offset += 2;
        for (uint8_t d = 0; d < _permanentDtcCount; ++d) {
            binBuf[offset]     = static_cast<uint8_t>((_permanentDtcs[d] >> 8) & 0xFF);
            binBuf[offset + 1] = static_cast<uint8_t>(_permanentDtcs[d] & 0xFF);
            offset += 2;
        }
    }
    //Сохранение блока сервиса 06 во флэш
    if (_s06Count > 0) {
        uint16_t s06Bytes = 2 + (_s06Count * 9);
        if (offset + s06Bytes <= OBD_ARBITER_MAX_BIN_SIZE) {
            binBuf[offset]     = 0x06;
            binBuf[offset + 1] = _s06Count;
            offset += 2;

            for (uint8_t i = 0; i < _s06Count; ++i) {
                binBuf[offset]     = _s06Tests[i].mid;
                binBuf[offset + 1] = _s06Tests[i].tid;
                binBuf[offset + 2] = _s06Tests[i].uasid;
                binBuf[offset + 3] = static_cast<uint8_t>((_s06Tests[i].val >> 8) & 0xFF);
                binBuf[offset + 4] = static_cast<uint8_t>(_s06Tests[i].val & 0xFF);
                binBuf[offset + 5] = static_cast<uint8_t>((_s06Tests[i].min >> 8) & 0xFF);
                binBuf[offset + 6] = static_cast<uint8_t>(_s06Tests[i].min & 0xFF);
                binBuf[offset + 7] = static_cast<uint8_t>((_s06Tests[i].max >> 8) & 0xFF);
                binBuf[offset + 8] = static_cast<uint8_t>(_s06Tests[i].max & 0xFF);
                offset += 9;
            }
        }
    }

    uint32_t savedUid = _activeUid;
    storage.DeleteRecord(savedUid);
    if (storage.StartNewCfgRecord(savedUid, offset) != RES_OK) return false;
    if (storage.WriteCfgRecordNextPart(binBuf, offset) != RES_OK) return false;
    return true;
}

uint32_t ObdIIProtocolArbiter::GetSupportedPidsMask(uint8_t service, uint8_t basePid) const {
    uint32_t mask = 0;
    for (uint8_t bit = 0; bit < 32; ++bit) {
        uint16_t checkPid = static_cast<uint16_t>(basePid) + 1 + bit;
        bool supported = false;
        if (checkPid <= 0xFF) {
            if (bit == 31) {
                for (uint8_t i = 0; i < _entriesCount; ++i) {
                    if (_entries[i].service == service && _entries[i].pid > checkPid) {
                        supported = true;
                    break;
                    }
                }
            } else {
                supported = (FindPid(service, static_cast<uint8_t>(checkPid)) != nullptr);
            }
        }
        if (supported) {
            mask |= (1UL << (31 - bit));
        }
    }
    return mask;
}

uint8_t ObdIIProtocolArbiter::ProcessRequest(uint8_t service, uint8_t pid, uint8_t* outPayload, uint8_t maxOutSize, uint8_t subParam) {
    if (!outPayload || maxOutSize < 3) return 0;
    if (!outPayload || maxOutSize < 1) return 0;
    // Service 0x02: Запрос данных стоп-кадра (Freeze Frame Data)
    if (service == 0x02) {
        return ProcessService02Request(pid, subParam, outPayload, maxOutSize);
    }
    // Service 0x03: Запрос сохранённых кодов неисправностей (DTC)
    if (service == 0x03) {
        uint8_t totalLen = 2 + (_dtcCount * 2);
        if (maxOutSize < totalLen) return 0;

        outPayload[0] = 0x43;
        outPayload[1] = _dtcCount;
        for (uint8_t i = 0; i < _dtcCount; ++i) {
            outPayload[2 + i * 2]     = static_cast<uint8_t>((_dtcs[i] >> 8) & 0xFF);
            outPayload[2 + i * 2 + 1] = static_cast<uint8_t>(_dtcs[i] & 0xFF);
        }
        return totalLen;
    }
    // Service 0x07: Запрос ожидающих кодов неисправностей (Pending DTC)
    if (service == 0x07) {
        uint8_t totalLen = 2 + (_pendingDtcCount * 2);
        if (maxOutSize < totalLen) return 0;

        outPayload[0] = 0x47;
        outPayload[1] = _pendingDtcCount;
        for (uint8_t i = 0; i < _pendingDtcCount; ++i) {
            outPayload[2 + i * 2]     = static_cast<uint8_t>((_pendingDtcs[i] >> 8) & 0xFF);
            outPayload[2 + i * 2 + 1] = static_cast<uint8_t>(_pendingDtcs[i] & 0xFF);
        }
        return totalLen;
    }
    // Service 0x0A: Запрос постоянных кодов неисправностей (Permanent DTC)
    if (service == 0x0A) {
        uint8_t totalLen = 2 + (_permanentDtcCount * 2);
        if (maxOutSize < totalLen) return 0;

        outPayload[0] = 0x4A;
        outPayload[1] = _permanentDtcCount;
        for (uint8_t i = 0; i < _permanentDtcCount; ++i) {
            outPayload[2 + i * 2]     = static_cast<uint8_t>((_permanentDtcs[i] >> 8) & 0xFF);
            outPayload[2 + i * 2 + 1] = static_cast<uint8_t>(_permanentDtcs[i] & 0xFF);
        }
        return totalLen;
    }
    // Service 0x04: Сброс кодов неисправностей (DTC) и гашение лампы MIL
    if (service == 0x04) {
        ClearAllDtcs();
        outPayload[0] = 0x44;
        return 1;
    }
    // Service 0x05: Мониторинг датчиков кислорода (TID в pid, O2SensorID в subParam)
    if (service == 0x05) {
        return ProcessService05Request(pid, subParam, outPayload, maxOutSize);
    }
    // Service 0x06: Результаты бортового мониторинга (On-Board Monitoring Test Results)
    if (service == 0x06) {
        return ProcessService06Request(pid, outPayload, maxOutSize);
    }
    // Service 0x09: Запрос информации об автомобиле (VIN, CALID, CVN, ECU Name)
    if (service == 0x09) {
        return ProcessService09Request(pid, outPayload, maxOutSize);
    }

    uint8_t responseService = service + 0x40;
    if (service == SHOW_CURRENT_DATA && (pid % 0x20 == 0)) {
        if (maxOutSize < 6) return 0;
        uint32_t mask = GetSupportedPidsMask(service, pid);
        if (pid > 0x00 && mask == 0) return 0;
        outPayload[0] = responseService;
        outPayload[1] = pid;
        outPayload[2] = static_cast<uint8_t>((mask >> 24) & 0xFF);
        outPayload[3] = static_cast<uint8_t>((mask >> 16) & 0xFF);
        outPayload[4] = static_cast<uint8_t>((mask >> 8)  & 0xFF);
        outPayload[5] = static_cast<uint8_t>(mask & 0xFF);
        return 6;
    }
    const ArbiterPidEntry* entry = FindPid(service, pid);
    if (!entry) return 0;
    uint8_t totalLen = 2 + entry->dataLen;
    if (maxOutSize < totalLen) return 0;
    outPayload[0] = responseService;
    outPayload[1] = pid;
    for (uint8_t i = 0; i < entry->dataLen; ++i) {
        uint8_t shift = (entry->dataLen - 1 - i) * 8;
        outPayload[2 + i] = static_cast<uint8_t>((entry->value >> shift) & 0xFF);
    }
return totalLen;
}

uint32_t ObdIIProtocolArbiter::GetService09SupportedMask(uint8_t basePid) const {
    if (basePid != 0x00) {
        return 0;
    }

    uint32_t mask = 0;
    if (_s09.hasVin)     mask |= (1UL << (32 - 0x02));
    if (_s09.hasCalid)   mask |= (1UL << (32 - 0x04));
    if (_s09.hasCvn)     mask |= (1UL << (32 - 0x06));
    if (_s09.hasEcuName) mask |= (1UL << (32 - 0x0A));
    return mask;
}

uint8_t ObdIIProtocolArbiter::ProcessService09Request(uint8_t pid, uint8_t* outPayload, uint8_t maxOutSize) const {
    if (pid == 0x00) {
        if (maxOutSize < 6) return 0;
        uint32_t mask = GetService09SupportedMask(0x00);
        if (mask == 0) return 0;

        outPayload[0] = 0x49;
        outPayload[1] = 0x00;
        outPayload[2] = static_cast<uint8_t>((mask >> 24) & 0xFF);
        outPayload[3] = static_cast<uint8_t>((mask >> 16) & 0xFF);
        outPayload[4] = static_cast<uint8_t>((mask >> 8)  & 0xFF);
        outPayload[5] = static_cast<uint8_t>(mask & 0xFF);
        return 6;
    }

    const uint8_t* srcPtr = nullptr;
    uint8_t dataLen = 0;

    switch (pid) {
        case 0x02:
            if (_s09.hasVin) {
                srcPtr = _s09.vin;
                dataLen = 17;
            }
            break;

        case 0x04:
            if (_s09.hasCalid) {
                srcPtr = _s09.calid;
                dataLen = 16;
            }
            break;

        case 0x06:
            if (_s09.hasCvn) {
                srcPtr = _s09.cvn;
                dataLen = 4;
            }
            break;

        case 0x0A:
            if (_s09.hasEcuName) {
                srcPtr = _s09.ecuName;
                dataLen = 20;
            }
            break;

        default:
            break;
    }

    if (srcPtr == nullptr || dataLen == 0) {
        return 0;
    }

    // Формат ответа SAE J1979 Service 09: [0x49, PID, MessageCount(0x01), ...Data...]
    uint8_t totalLen = 3 + dataLen;
    if (maxOutSize < totalLen) {
        return 0;
    }

    outPayload[0] = 0x49;
    outPayload[1] = pid;
    outPayload[2] = 0x01;
    memcpy(&outPayload[3], srcPtr, dataLen);
    return totalLen;
}

void ObdIIProtocolArbiter::SetDynamicEnabled(bool enabled) {
    if (_dynamicEnabled == enabled) {
        return;
    }

    uint32_t now = HAL_GetTick();
    if (!enabled) {
        // Запоминаем момент постановки на паузу
        _dynamicPauseTick = now;
    } else {
        // Сдвигаем стартовый тик на длительность паузы, чтобы фаза продолжилась с той же точки
        if (_dynamicPauseTick > 0) {
            _dynamicStartTick += (now - _dynamicPauseTick);
            _dynamicPauseTick = 0;
        }
    }

    _dynamicEnabled = enabled;
}

void ObdIIProtocolArbiter::SyncMilIndicatorWithDtcs() {
    // Если в профиле присутствует PID 0x01 (Monitor status since DTCs cleared) — обновляем бит MIL (A7) и счётчик ошибок (A0..A6)
    for (uint8_t i = 0; i < _entriesCount; ++i) {
        if (_entries[i].service == SHOW_CURRENT_DATA && _entries[i].pid == 0x01 && _entries[i].dataLen == 4) {
            uint8_t byteA = (_dtcCount > 0) ? (0x80U | (_dtcCount & 0x7FU)) : 0x00U;
            _entries[i].value = (_entries[i].value & 0x00FFFFFFUL) | (static_cast<uint32_t>(byteA) << 24);
            break;
        }
    }
}

bool ObdIIProtocolArbiter::AddDtc(uint16_t dtcCode) {
    if (dtcCode == 0 || _dtcCount >= OBD_ARBITER_MAX_DTCS) {
        return false;
    }
    for (uint8_t i = 0; i < _dtcCount; ++i) {
        if (_dtcs[i] == dtcCode) return false; // Дубликат
    }
    _dtcs[_dtcCount++] = dtcCode;
    SyncMilIndicatorWithDtcs();
    return true;
}

bool ObdIIProtocolArbiter::RemoveDtcByIndex(uint8_t idx) {
    if (idx >= _dtcCount) return false;
    for (uint8_t i = idx; i + 1 < _dtcCount; ++i) {
        _dtcs[i] = _dtcs[i + 1];
    }
    _dtcs[--_dtcCount] = 0;
    SyncMilIndicatorWithDtcs();
    return true;
}

void ObdIIProtocolArbiter::ClearAllDtcs() {
    memset(_dtcs, 0, sizeof(_dtcs));
    _dtcCount = 0;
    ClearPendingDtcs();   // Service 04 стирает и Confirmed (03), и Pending (07) DTC
    ClearFreezeFrame();   // Service 04 стирает Freeze Frame (02)
    // ВАЖНО: _permanentDtcs (Service 0A) по стандарту SAE J1979 НЕ стираются командой Service 04!
    SyncMilIndicatorWithDtcs();
}

void ObdIIProtocolArbiter::ClearFreezeFrame() {
    _ff = ArbiterFreezeFrameData{};
}

void ObdIIProtocolArbiter::ClearService05() {
    for (uint8_t i = 0; i < OBD_ARBITER_MAX_S05_ENTRIES; ++i) {
        _s05Entries[i] = ArbiterService05Entry{};
    }
    _s05Count = 0;
}

uint32_t ObdIIProtocolArbiter::GetFreezeFrameSupportedMask(uint8_t basePid) const {
    if (!_ff.hasData) return 0;

    uint32_t mask = 0;
    for (uint8_t bit = 0; bit < 32; ++bit) {
        uint16_t checkPid = static_cast<uint16_t>(basePid) + 1 + bit;
        bool supported = false;

        if (checkPid == 0x02) {
            supported = true; // PID 0x02 (DTC that caused freeze frame) всегда поддерживается при наличии стоп-кадра
        } else if (checkPid <= 0xFF) {
            if (bit == 31) {
                for (uint8_t i = 0; i < _ff.entriesCount; ++i) {
                    if (_ff.entries[i].pid > checkPid) {
                        supported = true;
                        break;
                    }
                }
            } else {
                for (uint8_t i = 0; i < _ff.entriesCount; ++i) {
                    if (_ff.entries[i].pid == static_cast<uint8_t>(checkPid)) {
                        supported = true;
                        break;
                    }
                }
            }
        }

        if (supported) {
            mask |= (1UL << (31 - bit));
        }
    }
    return mask;
}

uint8_t ObdIIProtocolArbiter::ProcessService02Request(uint8_t pid, uint8_t frameNum, uint8_t* outPayload, uint8_t maxOutSize) const {
    // По стандарту SAE J1979 поддерживается Freeze Frame #0 (frameNum == 0x00)
    if (!_ff.hasData || frameNum != 0x00) {
        return 0;
    }

    // 1. Запрос маски поддерживаемых PID стоп-кадра: [0x42, basePid, 0x00, Mask(4Б)]
    if (pid % 0x20 == 0) {
        if (maxOutSize < 7) return 0;
        uint32_t mask = GetFreezeFrameSupportedMask(pid);
        if (pid > 0x00 && mask == 0) return 0;

        outPayload[0] = 0x42;
        outPayload[1] = pid;
        outPayload[2] = 0x00; // Frame Number #0
        outPayload[3] = static_cast<uint8_t>((mask >> 24) & 0xFF);
        outPayload[4] = static_cast<uint8_t>((mask >> 16) & 0xFF);
        outPayload[5] = static_cast<uint8_t>((mask >> 8)  & 0xFF);
        outPayload[6] = static_cast<uint8_t>(mask & 0xFF);
        return 7;
    }

    // 2. Запрос кода DTC, вызвавшего стоп-кадр (PID 0x02): [0x42, 0x02, 0x00, DTC_Hi, DTC_Lo]
    if (pid == 0x02) {
        if (maxOutSize < 5) return 0;
        outPayload[0] = 0x42;
        outPayload[1] = 0x02;
        outPayload[2] = 0x00;
        outPayload[3] = static_cast<uint8_t>((_ff.triggerDtc >> 8) & 0xFF);
        outPayload[4] = static_cast<uint8_t>(_ff.triggerDtc & 0xFF);
        return 5;
    }

    // 3. Запрос замороженного значения конкретного PID: [0x42, PID, 0x00, ...Data...]
    for (uint8_t i = 0; i < _ff.entriesCount; ++i) {
        if (_ff.entries[i].pid == pid) {
            uint8_t totalLen = 3 + _ff.entries[i].dataLen;
            if (maxOutSize < totalLen) return 0;

            outPayload[0] = 0x42;
            outPayload[1] = pid;
            outPayload[2] = 0x00; // Frame Number #0
            for (uint8_t b = 0; b < _ff.entries[i].dataLen; ++b) {
                uint8_t shift = (_ff.entries[i].dataLen - 1 - b) * 8;
                outPayload[3 + b] = static_cast<uint8_t>((_ff.entries[i].value >> shift) & 0xFF);
            }
            return totalLen;
        }
    }

    return 0;
}

uint32_t ObdIIProtocolArbiter::GetService05SupportedMask(uint8_t sensorId, uint8_t baseTid) const {
    if (_s05Count == 0) {
        return 0;
    }

    uint32_t mask = 0;
    for (uint8_t bit = 0; bit < 32; ++bit) {
        uint16_t checkTid = static_cast<uint16_t>(baseTid) + 1 + bit;
        bool supported = false;

        if (checkTid <= 0xFF) {
            if (bit == 31) {
                for (uint8_t i = 0; i < _s05Count; ++i) {
                    if (_s05Entries[i].sensorId == sensorId && _s05Entries[i].tid > checkTid) {
                        supported = true;
                        break;
                    }
                }
            } else {
                for (uint8_t i = 0; i < _s05Count; ++i) {
                    if (_s05Entries[i].sensorId == sensorId &&
                        _s05Entries[i].tid == static_cast<uint8_t>(checkTid)) {
                        supported = true;
                        break;
                    }
                }
            }
        }

        if (supported) {
            mask |= (1UL << (31 - bit));
        }
    }
    return mask;
}

uint8_t ObdIIProtocolArbiter::ProcessService05Request(uint8_t tid, uint8_t sensorId, uint8_t* outPayload, uint8_t maxOutSize) const {
    if (_s05Count == 0) {
        return 0;
    }

    // Запрос битовой маски поддерживаемых TID для указанного датчика кислорода:
    // [0x45, baseTid, sensorId, M0, M1, M2, M3] (7 байт)
    if (tid % 0x20 == 0) {
        if (maxOutSize < 7) return 0;
        uint32_t mask = GetService05SupportedMask(sensorId, tid);
        if (mask == 0) return 0;

        outPayload[0] = 0x45;
        outPayload[1] = tid;
        outPayload[2] = sensorId;
        outPayload[3] = static_cast<uint8_t>((mask >> 24) & 0xFF);
        outPayload[4] = static_cast<uint8_t>((mask >> 16) & 0xFF);
        outPayload[5] = static_cast<uint8_t>((mask >> 8)  & 0xFF);
        outPayload[6] = static_cast<uint8_t>(mask & 0xFF);
        return 7;
    }

    // Запрос конкретного параметра TID для sensorId: [0x45, tid, sensorId, value] (4 байта)
    for (uint8_t i = 0; i < _s05Count; ++i) {
        if (_s05Entries[i].sensorId == sensorId && _s05Entries[i].tid == tid) {
            if (maxOutSize < 4) return 0;
            outPayload[0] = 0x45;
            outPayload[1] = tid;
            outPayload[2] = sensorId;
            outPayload[3] = _s05Entries[i].value;
            return 4;
        }
    }

    return 0;
}

bool ObdIIProtocolArbiter::AddPendingDtc(uint16_t dtcCode) {
    if (dtcCode == 0 || _pendingDtcCount >= OBD_ARBITER_MAX_DTCS) {
        return false;
    }
    for (uint8_t i = 0; i < _pendingDtcCount; ++i) {
        if (_pendingDtcs[i] == dtcCode) return false;
    }
    _pendingDtcs[_pendingDtcCount++] = dtcCode;
    return true;
}

void ObdIIProtocolArbiter::ClearPendingDtcs() {
    memset(_pendingDtcs, 0, sizeof(_pendingDtcs));
    _pendingDtcCount = 0;
}

bool ObdIIProtocolArbiter::AddPermanentDtc(uint16_t dtcCode) {
    if (dtcCode == 0 || _permanentDtcCount >= OBD_ARBITER_MAX_DTCS) {
        return false;
    }
    for (uint8_t i = 0; i < _permanentDtcCount; ++i) {
        if (_permanentDtcs[i] == dtcCode) return false;
    }
    _permanentDtcs[_permanentDtcCount++] = dtcCode;
    return true;
}

void ObdIIProtocolArbiter::ClearPermanentDtcs() {
    memset(_permanentDtcs, 0, sizeof(_permanentDtcs));
    _permanentDtcCount = 0;
}

void ObdIIProtocolArbiter::ClearService06() {
    for (uint8_t i = 0; i < OBD_ARBITER_MAX_S06_TESTS; ++i) {
        _s06Tests[i] = ArbiterService06Test{};
    }
    _s06Count = 0;
}

uint32_t ObdIIProtocolArbiter::GetService06SupportedMask(uint8_t baseMid) const {
    if (_s06Count == 0) {
        return 0;
    }

    uint32_t mask = 0;
    for (uint8_t bit = 0; bit < 32; ++bit) {
        uint16_t checkMid = static_cast<uint16_t>(baseMid) + 1 + bit;
        bool supported = false;

        if (checkMid <= 0xFF) {
            if (bit == 31) {
                // Флаг наличия поддерживаемых MID в следующем 32-битном диапазоне (0x20, 0x40, 0x60, 0x80, 0xA0)
                for (uint8_t i = 0; i < _s06Count; ++i) {
                    if (_s06Tests[i].mid > checkMid) {
                        supported = true;
                        break;
                    }
                }
            } else {
                for (uint8_t i = 0; i < _s06Count; ++i) {
                    if (_s06Tests[i].mid == static_cast<uint8_t>(checkMid)) {
                        supported = true;
                        break;
                    }
                }
            }
        }

        if (supported) {
            mask |= (1UL << (31 - bit));
        }
    }
    return mask;
}

uint8_t ObdIIProtocolArbiter::ProcessService06Request(uint8_t mid, uint8_t* outPayload, uint8_t maxOutSize) const {
    if (_s06Count == 0) {
        return 0;
    }

    // Битовая маска поддерживаемых MID (0x00, 0x20, 0x40, 0x60, 0x80, 0xA0, 0xC0, 0xE0)
    if (mid % 0x20 == 0) {
        if (maxOutSize < 6) return 0;
        uint32_t mask = GetService06SupportedMask(mid);
        if (mid > 0x00 && mask == 0) return 0;

        outPayload[0] = 0x46;
        outPayload[1] = mid;
        outPayload[2] = static_cast<uint8_t>((mask >> 24) & 0xFF);
        outPayload[3] = static_cast<uint8_t>((mask >> 16) & 0xFF);
        outPayload[4] = static_cast<uint8_t>((mask >> 8)  & 0xFF);
        outPayload[5] = static_cast<uint8_t>(mask & 0xFF);
        return 6;
    }

    // Сбор всех тестов, относящихся к запрошенному MID:
    // [0x46, MID, TID, UASID, ValHi, ValLo, MinHi, MinLo, MaxHi, MaxLo, ...]
    uint8_t pos = 1;
    bool foundAny = false;

    for (uint8_t i = 0; i < _s06Count; ++i) {
        if (_s06Tests[i].mid == mid) {
            if (pos + 9 > maxOutSize) break;

            outPayload[pos]     = _s06Tests[i].mid;
            outPayload[pos + 1] = _s06Tests[i].tid;
            outPayload[pos + 2] = _s06Tests[i].uasid;
            outPayload[pos + 3] = static_cast<uint8_t>((_s06Tests[i].val >> 8) & 0xFF);
            outPayload[pos + 4] = static_cast<uint8_t>(_s06Tests[i].val & 0xFF);
            outPayload[pos + 5] = static_cast<uint8_t>((_s06Tests[i].min >> 8) & 0xFF);
            outPayload[pos + 6] = static_cast<uint8_t>(_s06Tests[i].min & 0xFF);
            outPayload[pos + 7] = static_cast<uint8_t>((_s06Tests[i].max >> 8) & 0xFF);
            outPayload[pos + 8] = static_cast<uint8_t>(_s06Tests[i].max & 0xFF);
            pos += 9;
            foundAny = true;
        }
    }

    if (!foundAny) {
        return 0;
    }

    outPayload[0] = 0x46;
    return pos;
}

bool ObdIIProtocolArbiter::RemovePendingDtcByIndex(uint8_t idx) {
    if (idx >= _pendingDtcCount) return false;
    for (uint8_t i = idx; i + 1 < _pendingDtcCount; ++i) {
        _pendingDtcs[i] = _pendingDtcs[i + 1];
    }
    _pendingDtcs[--_pendingDtcCount] = 0;
    return true;
}

bool ObdIIProtocolArbiter::RemovePermanentDtcByIndex(uint8_t idx) {
    if (idx >= _permanentDtcCount) return false;
    for (uint8_t i = idx; i + 1 < _permanentDtcCount; ++i) {
        _permanentDtcs[i] = _permanentDtcs[i + 1];
    }
    _permanentDtcs[--_permanentDtcCount] = 0;
    return true;
}