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

uint8_t ObdIIProtocolArbiter::ProcessRequest(uint8_t service, uint8_t pid, uint8_t* outPayload, uint8_t maxOutSize) const {
    if (!outPayload || maxOutSize < 3) return 0;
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