#include "ObdIIProtocolArbiter.hpp"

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

void ObdIIProtocolArbiter::SetPidValue(uint8_t service, uint8_t pid, uint32_t value, uint8_t dataLen) {
    if (dataLen < 1) dataLen = 1;
    if (dataLen > 4) dataLen = 4;

    // Если PID уже есть — обновляем значение
    for (uint8_t i = 0; i < _entriesCount; ++i) {
        if (_entries[i].service == service && _entries[i].pid == pid) {
            _entries[i].value = value;
            _entries[i].dataLen = dataLen;
            return;
        }
    }

    // Иначе добавляем в свободный слот
    if (_entriesCount < OBD_ARBITER_MAX_ACTIVE_PIDS) {
        _entries[_entriesCount].service = service;
        _entries[_entriesCount].pid = pid;
        _entries[_entriesCount].dataLen = dataLen;
        _entries[_entriesCount].value = value;
        _entriesCount++;
    }
}

void ObdIIProtocolArbiter::InitDefault() {
    ClearAllPids();
    _activeUid = 0;
    _activeMakeCode = 0x02;
    strcpy(_activeModel, "Default");

    SetPidValue(SHOW_CURRENT_DATA, ENGINE_COOLANT_TEMPERATURE, 130, 1);
    SetPidValue(SHOW_CURRENT_DATA, ENGINE_SPEED_RPM, (255U << 8) | 44U, 2);
    SetPidValue(SHOW_CURRENT_DATA, VEHICLE_SPEED, 120, 1);
    SetPidValue(SHOW_CURRENT_DATA, INTAKE_AIR_TEMPERATURE, 60, 1);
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

    uint8_t makeCode  = binBuf[0];
    uint8_t serviceId = binBuf[9];
    uint8_t pidCount  = binBuf[10];

    ClearAllPids();
    _activeUid = uid;
    _activeMakeCode = makeCode;
    memcpy(_activeModel, &binBuf[1], CAR_MODEL_NAME_SIZE);
    _activeModel[CAR_MODEL_NAME_SIZE] = '\0';

    for (int i = CAR_MODEL_NAME_SIZE - 1; i >= 0; --i) {
        if (_activeModel[i] == ' ') {
            _activeModel[i] = '\0';
        } else {
            break;
        }
    }

    uint16_t offset = 11;
    for (uint8_t i = 0; i < pidCount; ++i) {
        if (offset + 3 > fileSize) break;

        uint16_t pidNum = (static_cast<uint16_t>(binBuf[offset]) << 8) | binBuf[offset + 1];
        uint8_t  len    = binBuf[offset + 2];
        offset += 3;

        if (len < 1 || len > 6 || (offset + len) > fileSize) break;

        uint32_t val = 0;
        for (uint8_t b = 0; b < len; ++b) {
            val = (val << 8) | binBuf[offset + b];
        }
        offset += len;

        if (pidNum <= 0xFF) {
            SetPidValue(serviceId, static_cast<uint8_t>(pidNum), val, len);
        }
    }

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
    if (!outPayload || maxOutSize < 3) {
        return 0;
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
    if (!entry) {
        return 0;
    }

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

bool ObdIIProtocolArbiter::UpdateActivePidRawValue(uint8_t idx, uint32_t newRawValue) {
    if (idx >= _entriesCount) {
        return false;
    }
    _entries[idx].value = newRawValue;
    return true;
}

bool ObdIIProtocolArbiter::SaveConfigToStorage(NoFsStorage& storage) {
    if (_activeUid == 0 || !storage.IsInit() || _entriesCount == 0) {
        return false;
    }

    uint8_t binBuf[OBD_ARBITER_MAX_BIN_SIZE];
    memset(binBuf, 0, sizeof(binBuf));

    // 1. Формируем 11-байтовый заголовок .bin (согласно PROTOCOL.md)
    binBuf[0] = _activeMakeCode;
    memset(&binBuf[1], ' ', CAR_MODEL_NAME_SIZE);
    size_t modelLen = strlen(_activeModel);
    if (modelLen > CAR_MODEL_NAME_SIZE) modelLen = CAR_MODEL_NAME_SIZE;
    memcpy(&binBuf[1], _activeModel, modelLen);

    binBuf[9]  = _entries[0].service; // Service ID (обычно 0x01)
    binBuf[10] = _entriesCount;

    // 2. Упаковываем все активные PID в Big-Endian
    uint16_t offset = 11;
    for (uint8_t i = 0; i < _entriesCount; ++i) {
        uint8_t len = _entries[i].dataLen;
        if (offset + 3 + len > OBD_ARBITER_MAX_BIN_SIZE) {
            break;
        }

        binBuf[offset]     = 0x00;               // PID_Hi
        binBuf[offset + 1] = _entries[i].pid;    // PID_Lo
        binBuf[offset + 2] = len;                // DataLen
        offset += 3;

        for (uint8_t b = 0; b < len; ++b) {
            uint8_t shift = (len - 1 - b) * 8;
            binBuf[offset + b] = static_cast<uint8_t>((_entries[i].value >> shift) & 0xFF);
        }
        offset += len;
    }

    // 3. Перезаписываем слот во Flash под тем же UID
    uint32_t savedUid = _activeUid;
    storage.DeleteRecord(savedUid);

    if (storage.StartNewCfgRecord(savedUid, offset) != RES_OK) {
        return false;
    }
    if (storage.WriteCfgRecordNextPart(binBuf, offset) != RES_OK) {
        return false;
    }

    return true;
}