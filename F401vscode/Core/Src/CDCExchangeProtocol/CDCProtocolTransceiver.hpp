#ifndef CDCPROTOCOLTRANSCEIVER_HPP_
#define CDCPROTOCOLTRANSCEIVER_HPP_

#include <cstdint>
#include <cstring>
#include "etl/vector.h"
#include "etl/queue.h"
#include "FileUIDGenerator.hpp"
#include "NoFsStorage.hpp"

extern "C" {
    void setUsartTxBuffer(uint8_t *Buf, uint16_t Len);
    void transmitToUsart(void);
}

class CDCProtocolTransceiver
{
public:
    static constexpr uint8_t StartByte = 0xAA;
    static constexpr uint8_t EndByte   = 0x06;
    static constexpr uint8_t MaxPacketSize = 64;
    static constexpr uint8_t PayloadSize   = 60;

    enum ReceiveMode {
        DEFAULT = 0,
        TRANSFER_START,         // Приём 8-байтового заголовка записи файла (0xCC)
        RECEIVING_IN_PROGRESS,  // Приём 64-байтовых кадров файла от ПК
        UPLOAD_CATALOG,         // Отдача списка слотов Flash по запросам 0xB1
        UPLOAD_FILE             // Отдача 64-байтовых кадров файла в ПК после 0xB2
    };

    enum TransmitMode {
        TRANSMIT_IDLE = 0,
        TRANSMIT_OK,            // [0xAA, 0x00, 0x06]
        TRANSMIT_FAIL           // [0xAA, 0xFF, 0x06]
    };

    // Структура 16-байтового дескриптора слота во Flash (1Б марка + 8Б модель + 7Б резерв)
    struct SlotDescriptor {
        uint8_t makeCode;
        char model[8];
        uint8_t reserved[7];
    };

    enum CDCState {
        CDCDisconnected = 0,
        CDCFree,
        CDCCommandAwaiting,
        CDCFilesInfoTransmitting,
        CDCFileMetaDataReceiving,
        CDCFileReceiving,
        CDCFileReceivingFinished,
        CDCFileMetaDataTransmitting,
        CDCFileTransmitting
    };

    CDCProtocolTransceiver();
    virtual ~CDCProtocolTransceiver() = default;

    void Receive() {}   // Приём идёт напрямую в очередь из CDC_Receive_FS
    void Process();     // Вызывать в StartCdcProcessTask
    void Transmit();    // Вызывать в StartCdcTxRxTask

    void ParseBuffer();
    void PushToRxQueue(const uint8_t* data, uint32_t len);

    bool IsConnected() const { return _connected; }
    ReceiveMode GetCurrentReceiveMode() const { return _currentReceiveMode; }
    CDCState GetStateOfTheStateMachine() const {
        if (!_connected) {
            return CDCFree; 
        }
        switch (_currentReceiveMode) {
            case RECEIVING_IN_PROGRESS:
                return CDCFileReceiving;
            case UPLOAD_CATALOG:
                return CDCFilesInfoTransmitting;
            case UPLOAD_FILE:
                return CDCFileTransmitting;
            case DEFAULT:
            default:
                return CDCCommandAwaiting;
        }
    }

protected:
    // --- Виртуальные хуки для работы с твоей SPI Flash на 128 Мбит ---
    // Переопредели их в классе-наследнике (или впиши вызовы драйвера Flash прямо в .cpp)

    // 1. Подготовка Flash к записи нового файла (например, стирание сектора/блока)
    bool OnFlashPrepareWrite(uint16_t fileSize, uint16_t totalPackets);

    // 2. Запись очередного 60-байтового куска файла (packetIndex = 0 .. totalPackets - 1)
    bool OnFlashWriteChunk(uint16_t packetIndex, const uint8_t* data, uint8_t len);

    // 3. Финализация записи файла во Flash (обновление таблицы слотов)
    bool OnFlashFinishWrite();

    // 4. Чтение 16-байтового дескриптора слота по индексу (0, 1, 2...). Вернуть false, если слотов больше нет
    virtual bool OnFlashReadSlotDescriptor(uint16_t slotIndex, SlotDescriptor& outDesc) { return false; }

    // 5. Открытие выбранного слота для чтения. Вернуть размер файла в байтах (0 — если ошибка/пусто)
    virtual uint16_t OnFlashOpenSlotForRead(uint16_t slotIndex) { return 0; }

    // 6. Чтение 60 байт файла из открытого слота по смещению offset
    virtual bool OnFlashReadChunk(uint32_t offset, uint8_t* outData, uint8_t len) { return false; }

private:
    using PacketBuffer = etl::vector<uint8_t, MaxPacketSize>;

    etl::queue<PacketBuffer, 16> _rxQueue;
    etl::queue<PacketBuffer, 16> _txQueue;

    ReceiveMode _currentReceiveMode = DEFAULT;
    bool _connected = false;

    // Переменные состояния приёма файла (ПК -> МК)
    uint16_t _rxExpectedFileSize = 0;
    uint16_t _rxTotalPackets = 0;
    uint16_t _rxNextPacketIndex = 0;

    // Переменные состояния выгрузки каталога и файла (МК -> ПК)
    uint16_t _catalogNextSlotIndex = 0;
    uint16_t _txFileSize = 0;
    uint16_t _txTotalPackets = 0;
    uint16_t _txNextPacketIndex = 0;

    void SetCurrentReceiveMode(ReceiveMode mode) { _currentReceiveMode = mode; }
    void EnqueueTxPacket(const PacketBuffer& packet);
    void EnqueueAck(bool ok);
    void EnqueueUploadHeader(uint16_t fileSize, uint16_t totalPackets);
    void EnqueueNextFilePacket();
};

#endif /* CDCPROTOCOLTRANSCEIVER_HPP_ */