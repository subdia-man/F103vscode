#pragma once

#include <cstdint>
#include <cstring>
#include "NoFsStorage.hpp"
#include "OBDIIPidsDefinitions.hpp"

#define OBD_ARBITER_MAX_ACTIVE_PIDS 64
#define OBD_ARBITER_MAX_DTCS        16
#define OBD_ARBITER_MAX_FF_PIDS     24
#define OBD_ARBITER_MAX_S05_ENTRIES 32
#define OBD_ARBITER_MAX_S06_TESTS   24
#define OBD_ARBITER_MAX_BIN_SIZE    1024

enum class PidDynamicMode : uint8_t {
    Static = 0,
    Sweep  = 1, // Треугольник: Min -> Max -> Min
    Ramp   = 2, // Пила: Min -> Max, сброс в Min
    Wave   = 3  // Синусоида между Min и Max
};

struct ArbiterPidEntry {
    uint8_t        service  = 0;
    uint8_t        pid      = 0;
    uint8_t        dataLen  = 1;
    PidDynamicMode dynMode  = PidDynamicMode::Static;
    uint32_t       value    = 0; // Текущее актуальное значение (отдаётся по CAN / K-Line / BLE)
    uint32_t       minValue = 0;
    uint32_t       maxValue = 0;
    uint16_t       periodMs = 0;
};

struct ArbiterService09Data {
    bool    hasVin     = false;
    uint8_t vin[17]    = {0};

    bool    hasCalid   = false;
    uint8_t calid[16]  = {0};

    bool    hasCvn     = false;
    uint8_t cvn[4]     = {0};

    bool    hasEcuName = false;
    uint8_t ecuName[20]= {0};
};

struct ArbiterFreezeFrameEntry {
    uint8_t  pid     = 0;
    uint8_t  dataLen = 1;
    uint32_t value   = 0;
};

struct ArbiterFreezeFrameData {
    bool                    hasData    = false;
    uint16_t                triggerDtc = 0x0000; // PID 0x02 внутри Freeze Frame
    ArbiterFreezeFrameEntry entries[OBD_ARBITER_MAX_FF_PIDS];
    uint8_t                 entriesCount = 0;
};

struct ArbiterService05Entry {
    uint8_t sensorId = 0; // 0x01 (B1S1), 0x02 (B1S2)
    uint8_t tid      = 0; // 0x01 .. 0x0A
    uint8_t value    = 0; // 1 байт raw
};

struct ArbiterService06Test {
    uint8_t  mid   = 0;
    uint8_t  tid   = 0;
    uint8_t  uasid = 0;
    uint16_t val   = 0;
    uint16_t min   = 0;
    uint16_t max   = 0;
};

class ObdIIProtocolArbiter {
public:
    ObdIIProtocolArbiter() = default;

    void InitDefault();
    bool LoadConfigFromStorage(NoFsStorage& storage, uint32_t uid);

    void UpdateDynamicValues(uint32_t nowMs);
    void SetDynamicEnabled(bool enabled);
    bool IsDynamicEnabled() const { return _dynamicEnabled; }
    bool HasDynamicPids() const;

    // Увеличен буфер ответа: до 34 байт (для 16 ошибок DTC в Service 0x03)
    uint8_t ProcessRequest(uint8_t service, uint8_t pid, uint8_t* outPayload, uint8_t maxOutSize, uint8_t subParam = 0x00);
    uint32_t GetSupportedPidsMask(uint8_t service, uint8_t basePid) const;

    uint32_t GetActiveUid() const { return _activeUid; }
    uint8_t  GetActiveMakeCode() const { return _activeMakeCode; }
    const char* GetActiveModel() const { return _activeModel; }
    const ArbiterService09Data& GetService09Data() const { return _s09; }

    uint8_t GetActiveEntriesCount() const { return _entriesCount; }
    const ArbiterPidEntry* GetActiveEntryByIndex(uint8_t idx) const {
        return (idx < _entriesCount) ? &_entries[idx] : nullptr;
    }

    // Методы управления ошибками DTC (Service 0x03 / 0x04)
    uint8_t  GetDtcCount() const { return _dtcCount; }
    uint16_t GetDtcByIndex(uint8_t idx) const { return (idx < _dtcCount) ? _dtcs[idx] : 0; }
    bool     AddDtc(uint16_t dtcCode);
    bool     RemoveDtcByIndex(uint8_t idx);
    void     ClearAllDtcs();

    bool UpdateActivePidRawValue(uint8_t idx, uint32_t newRawValue);
    bool SaveConfigToStorage(NoFsStorage& storage);

    bool HasAnyService09Data() const {
    return _s09.hasVin || _s09.hasCalid || _s09.hasCvn || _s09.hasEcuName;}
    // Методы работы со стоп-кадром (Service 0x02 - Freeze Frame)
    bool HasFreezeFrameData() const { return _ff.hasData; }
    const ArbiterFreezeFrameData& GetFreezeFrameData() const { return _ff; }
    void ClearFreezeFrame();
    // Методы управления Pending DTC (Service 0x07) и Permanent DTC (Service 0x0A)
    uint8_t  GetPendingDtcCount() const { return _pendingDtcCount; }
    uint16_t GetPendingDtcByIndex(uint8_t idx) const { return (idx < _pendingDtcCount) ? _pendingDtcs[idx] : 0; }
    bool     AddPendingDtc(uint16_t dtcCode);
    void     ClearPendingDtcs();

    uint8_t  GetPermanentDtcCount() const { return _permanentDtcCount; }
    uint16_t GetPermanentDtcByIndex(uint8_t idx) const { return (idx < _permanentDtcCount) ? _permanentDtcs[idx] : 0; }
    bool     AddPermanentDtc(uint16_t dtcCode);
    void     ClearPermanentDtcs();
    
    bool     RemovePendingDtcByIndex(uint8_t idx);
    bool     RemovePermanentDtcByIndex(uint8_t idx);

    uint8_t  GetService05Count() const { return _s05Count; }
    const ArbiterService05Entry* GetService05EntryByIndex(uint8_t idx) const {
        return (idx < _s05Count) ? &_s05Entries[idx] : nullptr;
    }

    uint8_t  GetService06Count() const { return _s06Count; }
    const ArbiterService06Test* GetService06TestByIndex(uint8_t idx) const {
        return (idx < _s06Count) ? &_s06Tests[idx] : nullptr;
    }

private:
    ArbiterPidEntry _entries[OBD_ARBITER_MAX_ACTIVE_PIDS];
    uint8_t  _entriesCount = 0;

    uint16_t _dtcs[OBD_ARBITER_MAX_DTCS] = {0};
    uint8_t  _dtcCount = 0;
    uint16_t _pendingDtcs[OBD_ARBITER_MAX_DTCS] = {0};
    uint8_t  _pendingDtcCount = 0;
    uint16_t _permanentDtcs[OBD_ARBITER_MAX_DTCS] = {0};
    uint8_t  _permanentDtcCount = 0;

    ArbiterService09Data _s09{};
    uint32_t _activeUid = 0;
    uint8_t  _activeMakeCode = 0;
    char     _activeModel[CAR_MODEL_NAME_SIZE + 1] = {0};

    bool     _dynamicEnabled = true;
    uint32_t _dynamicStartTick = 0;
    uint32_t _dynamicPauseTick = 0;
    ArbiterFreezeFrameData _ff{};
    ArbiterService05Entry _s05Entries[OBD_ARBITER_MAX_S05_ENTRIES];
    uint8_t _s05Count = 0;
    ArbiterService06Test _s06Tests[OBD_ARBITER_MAX_S06_TESTS];
    uint8_t _s06Count = 0;

    void ClearAllPids();
    void SyncMilIndicatorWithDtcs();
    void SetPidEntry(uint8_t service, uint8_t pid, uint8_t dataLen, PidDynamicMode mode,
                     uint32_t minVal, uint32_t maxVal, uint16_t periodMs);
    const ArbiterPidEntry* FindPid(uint8_t service, uint8_t pid) const;
    uint32_t GetService09SupportedMask(uint8_t basePid) const;
    uint8_t  ProcessService09Request(uint8_t pid, uint8_t* outPayload, uint8_t maxOutSize) const;
    uint32_t ComputeInterpolatedValue(const ArbiterPidEntry& entry, uint32_t elapsedMs) const;
    uint32_t GetFreezeFrameSupportedMask(uint8_t basePid) const;
    uint8_t  ProcessService02Request(uint8_t pid, uint8_t frameNum, uint8_t* outPayload, uint8_t maxOutSize) const;
    void     ClearService05();
    uint32_t GetService05SupportedMask(uint8_t sensorId, uint8_t baseTid) const;
    uint8_t  ProcessService05Request(uint8_t tid, uint8_t sensorId, uint8_t* outPayload, uint8_t maxOutSize) const;
    void     ClearService06();
    uint32_t GetService06SupportedMask(uint8_t baseMid) const;
    uint8_t  ProcessService06Request(uint8_t mid, uint8_t* outPayload, uint8_t maxOutSize) const;

};