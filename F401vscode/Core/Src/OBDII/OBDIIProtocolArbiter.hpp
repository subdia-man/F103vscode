#pragma once

#include <cstdint>
#include <cstring>
#include "NoFsStorage.hpp"
#include "OBDIIPidsDefinitions.hpp"

#define OBD_ARBITER_MAX_ACTIVE_PIDS 64   // Максимум активных PID одновременно
#define OBD_ARBITER_MAX_BIN_SIZE    512  // Временный буфер на стеке при чтении .bin

struct ArbiterPidEntry {
    uint8_t  service = 0;
    uint8_t  pid = 0;
    uint8_t  dataLen = 1;
    uint32_t value = 0;
};

class ObdIIProtocolArbiter {
public:
    ObdIIProtocolArbiter() = default;

    void InitDefault();
    bool LoadConfigFromStorage(NoFsStorage& storage, uint32_t uid);
    uint8_t ProcessRequest(uint8_t service, uint8_t pid, uint8_t* outPayload, uint8_t maxOutSize) const;
    uint32_t GetSupportedPidsMask(uint8_t service, uint8_t basePid) const;

    uint32_t GetActiveUid() const { return _activeUid; }
    uint8_t  GetActiveMakeCode() const { return _activeMakeCode; }
    const char* GetActiveModel() const { return _activeModel; }

    uint8_t GetActiveEntriesCount() const { return _entriesCount; }
    const ArbiterPidEntry* GetActiveEntryByIndex(uint8_t idx) const {
        return (idx < _entriesCount) ? &_entries[idx] : nullptr;
    }
    // Обновить сырое значение PID по индексу в таблице активных записей (применяется на лету в RAM)
    bool UpdateActivePidRawValue(uint8_t idx, uint32_t newRawValue);
    // Перезаписать текущую конфигурацию из RAM обратно во Flash W25Q128 под тем же UID
    bool SaveConfigToStorage(NoFsStorage& storage);


private:
    ArbiterPidEntry _entries[OBD_ARBITER_MAX_ACTIVE_PIDS];
    uint8_t  _entriesCount = 0;
    uint32_t _activeUid = 0;
    uint8_t  _activeMakeCode = 0;
    char     _activeModel[CAR_MODEL_NAME_SIZE + 1] = {0};

    void ClearAllPids();
    void SetPidValue(uint8_t service, uint8_t pid, uint32_t value, uint8_t dataLen);
    const ArbiterPidEntry* FindPid(uint8_t service, uint8_t pid) const;
};