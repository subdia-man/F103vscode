#ifndef CDCPROTOCOLTRANSCEIVER_HPP_
#define CDCPROTOCOLTRANSCEIVER_HPP_

#include <cstdint>
#include <cstring>
#include "etl/delegate.h"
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
    struct __attribute__((packed)) SlotDescriptor {
        uint8_t makeCode;
        char model[8];
        uint32_t uid;
        uint8_t reserved[3];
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

    enum ActiveChannel : uint8_t {
        CHANNEL_USB  = 0,
        CHANNEL_UART = 1
    };

    using ConnectionCallback = etl::delegate<void(bool)>;
	void SetConnectionCallback(ConnectionCallback cb) { _onConnectionChanged = cb; }
    ActiveChannel GetActiveChannel() const { return _activeChannel; }
    CDCProtocolTransceiver();
    virtual ~CDCProtocolTransceiver() = default;
    //USB/Wi-Fi arbitration
    void PushToRxQueue(const uint8_t* data, uint32_t len);
    void PushToRxQueueFromUart(const uint8_t* data, uint32_t len);

    void Receive() {}   // Приём идёт напрямую в очередь из CDC_Receive_FS
    void Process();     // Вызывать в StartCdcProcessTask
    void Transmit();    // Вызывать в StartCdcTxRxTask

    void ParseBuffer();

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
 
    bool OnFlashPrepareWrite(uint16_t fileSize, uint16_t totalPackets);
    bool OnFlashWriteChunk(uint16_t packetIndex, const uint8_t* data, uint8_t len);
    bool OnFlashFinishWrite();
    bool OnFlashReadSlotDescriptor(uint16_t slotIndex, SlotDescriptor& outDesc);
    uint16_t OnFlashOpenSlotForRead(uint16_t slotIndex);
    bool OnFlashDeleteSlot(uint16_t slotIndex);
    bool OnFlashReadChunk(uint32_t offset, uint8_t* outData, uint8_t len);

private:
    using PacketBuffer = etl::vector<uint8_t, MaxPacketSize>;

    etl::queue<PacketBuffer, 16> _rxQueue;
    etl::queue<PacketBuffer, 16> _txQueue;

    ReceiveMode _currentReceiveMode = DEFAULT;
    bool _connected = false;
    ConnectionCallback _onConnectionChanged;
    ActiveChannel _activeChannel = CHANNEL_USB;

	void SetConnected(bool connected) {
    	if (_connected != connected) {
        	_connected = connected;
        	if (_onConnectionChanged.is_valid()) {
            	_onConnectionChanged(_connected);
        	}
    	}
    	return;
	}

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