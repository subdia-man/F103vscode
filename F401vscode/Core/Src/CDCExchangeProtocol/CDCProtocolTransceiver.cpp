#include "CDCProtocolTransceiver.hpp"
#include "FreeRTOS.h"
#include "task.h"
#include "LcdExplorer.hpp"

extern LcdExplorer _lcdExplorer;
extern NoFsStorage _noFsStorage;
extern FileUIDGenerator _fileUidGenerator;
static CDCProtocolTransceiver* g_transceiverInstance = nullptr;

extern "C" void pushRxDataToQueue(uint8_t *Buf, uint32_t Len) {
    if (g_transceiverInstance != nullptr) {
        g_transceiverInstance->PushToRxQueue(Buf, Len);
    }
}

extern UART_HandleTypeDef huart1;

CDCProtocolTransceiver::CDCProtocolTransceiver() {
    g_transceiverInstance = this;
}

// Вызывается из прерывания USB (CDC_Receive_FS) -> используем ISR-критическую секцию
void CDCProtocolTransceiver::PushToRxQueue(const uint8_t* data, uint32_t len) {
    if (data == nullptr || len == 0) {
        return;
    }

    _activeChannel = CHANNEL_USB;

    uint32_t copyLen = (len > MaxPacketSize) ? MaxPacketSize : len;
    PacketBuffer packet;
    packet.resize(copyLen);
    std::memcpy(packet.data(), data, copyLen);

    UBaseType_t savedInterruptStatus = taskENTER_CRITICAL_FROM_ISR();
    if (!_rxQueue.full()) {
        _rxQueue.push(packet);
    }
    taskEXIT_CRITICAL_FROM_ISR(savedInterruptStatus);
}

// Потокобезопасная постановка любого пакета в очередь на отправку (из задачи FreeRTOS)
void CDCProtocolTransceiver::EnqueueTxPacket(const PacketBuffer& packet) {
    taskENTER_CRITICAL();
    if (!_txQueue.full()) {
        _txQueue.push(packet);
    }
    taskEXIT_CRITICAL();
}

void CDCProtocolTransceiver::Process() {
    ParseBuffer();
}

void CDCProtocolTransceiver::Transmit() {
    PacketBuffer buffer;
    bool hasData = false;

    taskENTER_CRITICAL();
    if (!_txQueue.empty()) {
        buffer = _txQueue.front();
        _txQueue.pop();
        hasData = true;
    }
    taskEXIT_CRITICAL();

    if (hasData) {
        if (_activeChannel == CHANNEL_UART) {
            HAL_UART_Transmit(&huart1, buffer.data(), static_cast<uint16_t>(buffer.size()), 200);
        } else {
            setUsartTxBuffer(buffer.data(), static_cast<uint16_t>(buffer.size()));
            transmitToUsart();
        }
    } else if (_activeChannel == CHANNEL_USB) {
        transmitToUsart();
    }
}

void CDCProtocolTransceiver::EnqueueAck(bool ok) {
    PacketBuffer ack;
    ack.push_back(StartByte);
    ack.push_back(ok ? 0x00 : 0xFF);
    ack.push_back(EndByte);
    EnqueueTxPacket(ack);
}

void CDCProtocolTransceiver::EnqueueUploadHeader(uint16_t fileSize, uint16_t totalPackets) {
    PacketBuffer hdr;
    hdr.resize(8, 0x00);
    hdr[0] = StartByte;
    hdr[1] = 0xCC;
    hdr[2] = static_cast<uint8_t>((fileSize >> 8) & 0xFF);
    hdr[3] = static_cast<uint8_t>(fileSize & 0xFF);
    hdr[4] = MaxPacketSize; // 0x40 (64 байта)
    hdr[5] = static_cast<uint8_t>((totalPackets >> 8) & 0xFF);
    hdr[6] = static_cast<uint8_t>(totalPackets & 0xFF);
    hdr[7] = 0x00;
    EnqueueTxPacket(hdr);
}

void CDCProtocolTransceiver::EnqueueNextFilePacket() {
    if (_txNextPacketIndex >= _txTotalPackets) {
        return;
    }

    PacketBuffer frame;
    frame.resize(MaxPacketSize, 0x00);
    frame[0] = StartByte;
    frame[1] = static_cast<uint8_t>((_txNextPacketIndex >> 8) & 0xFF);
    frame[2] = static_cast<uint8_t>(_txNextPacketIndex & 0xFF);

    uint32_t offset = static_cast<uint32_t>(_txNextPacketIndex) * PayloadSize;
    uint32_t remaining = (_txFileSize > offset) ? (_txFileSize - offset) : 0;
    uint8_t bytesToRead = (remaining > PayloadSize) ? PayloadSize : static_cast<uint8_t>(remaining);

    if (bytesToRead > 0) {
        OnFlashReadChunk(offset, &frame[3], bytesToRead);
    }

    frame[63] = 0x00; // Резервный байт
    EnqueueTxPacket(frame);
    _txNextPacketIndex++;
}

void CDCProtocolTransceiver::ParseBuffer() {
    PacketBuffer rxBuffer;

    taskENTER_CRITICAL();
    if (_rxQueue.empty()) {
        taskEXIT_CRITICAL();
        return;
    }
    rxBuffer = _rxQueue.front();
    _rxQueue.pop(); // Сразу безопасно извлекаем пакет — он гарантированно не зациклится!
    taskEXIT_CRITICAL();

    if (rxBuffer.size() < 3 || rxBuffer[0] != StartByte) {
        return;
    }

    switch (_currentReceiveMode) {
        case DEFAULT: {
            switch (rxBuffer[1]) {
                // 1. Проверка связи (Handshake): [0xAA, 0x00, 0x06]
                case 0x00: {
                    if (rxBuffer[2] == EndByte) {
                        SetConnected(true);
                        EnqueueAck(true);
                    } else {
                        EnqueueAck(false);
                    }
                } break;

                // 2. Запрос на отключение: [0xAA, 0xFF, 0x06]
                case 0xFF: {
                    if (rxBuffer[2] == EndByte) {
                        // Если МК занят критической задачей, можно ответить enqueueAck(false)
                        SetConnected(false);
                        EnqueueAck(true);
                    } else {
                        EnqueueAck(false);
                    }
                } break;

                // 3. Старт передачи файла от ПК в МК: [0xAA, 0xCC, SizeH, SizeL, 0x40, CntH, CntL, 0x00]
                case 0xCC: {
                    if (rxBuffer.size() >= 8) {
                        uint16_t fileSize     = (static_cast<uint16_t>(rxBuffer[2]) << 8) | rxBuffer[3];
                        uint8_t  packetSize   = rxBuffer[4];
                        uint16_t packetsCount = (static_cast<uint16_t>(rxBuffer[5]) << 8) | rxBuffer[6];

                        if (packetSize == MaxPacketSize && packetsCount > 0 && 
                        	OnFlashPrepareWrite(fileSize, packetsCount)) {
                            _rxExpectedFileSize = fileSize;
                            _rxTotalPackets     = packetsCount;
                            _rxNextPacketIndex  = 0;
                            SetCurrentReceiveMode(RECEIVING_IN_PROGRESS);
                            EnqueueAck(true);
                        } else {
                            EnqueueAck(false);
                        }
                    } else {
                        EnqueueAck(false);
                    }
                } break;

                // 4. Вход в каталог Flash [0xAA, 0xBB, 0x06] или команда веб-пульта [0xAA, 0xBB, cmd, argH, argL, 0x06]
                case 0xBB: {
                    if (rxBuffer.size() == 3 && rxBuffer[2] == EndByte) {
                        _catalogNextSlotIndex = 0;
                        _noFsStorage.PrepareFilesSlotData();
                        SetCurrentReceiveMode(UPLOAD_CATALOG);
                        EnqueueAck(true);
                    } else if (rxBuffer.size() >= 6 && rxBuffer[5] == EndByte) {
                        uint8_t  webCmd = rxBuffer[2];
                        uint16_t webArg = (static_cast<uint16_t>(rxBuffer[3]) << 8) | rxBuffer[4];
                        _lcdExplorer.ExecuteRemoteWebCmd(webCmd, webArg);
                    } else {
                        EnqueueAck(false);
                    }
                } break;
                // 5. Удаление слота во Flash из основного режима: [0xAA, 0xB3, SlotH, SlotL, 0x06]
                case 0xB3: {
                    if (rxBuffer.size() >= 5 && rxBuffer[4] == EndByte) {
                        uint16_t selectedSlot = (static_cast<uint16_t>(rxBuffer[2]) << 8) | rxBuffer[3];
                        bool deleted = OnFlashDeleteSlot(selectedSlot);
                        EnqueueAck(deleted);
                    } else {
                        EnqueueAck(false);
                    }
                } break;

                default: {
                    EnqueueAck(false);
                } break;
            }
        } break;

        // Режим приёма 64-байтовых пакетов данных от ПК: [0xAA, IdxH, IdxL, ...60 байт..., 0x00]
        case RECEIVING_IN_PROGRESS: {
            // Аварийный сброс по команде отключения [0xAA, 0xFF, 0x06]
            if (rxBuffer.size() == 3 && rxBuffer[1] == 0xFF && rxBuffer[2] == EndByte) {
                SetConnected(false);
                SetCurrentReceiveMode(DEFAULT);
                EnqueueAck(true);
                break;
            }

            if (rxBuffer.size() >= MaxPacketSize) {
                uint16_t packetIdx = (static_cast<uint16_t>(rxBuffer[1]) << 8) | rxBuffer[2];

                if (packetIdx == _rxNextPacketIndex) {
                    uint32_t offset = static_cast<uint32_t>(packetIdx) * PayloadSize;
                    uint32_t remaining = (_rxExpectedFileSize > offset) ? (_rxExpectedFileSize - offset) : 0;
                    uint8_t validBytes = (remaining > PayloadSize) ? PayloadSize : static_cast<uint8_t>(remaining);

                    if (OnFlashWriteChunk(packetIdx, &rxBuffer[3], validBytes)) {
                        _rxNextPacketIndex++;

                        if (_rxNextPacketIndex >= _rxTotalPackets) {
                            bool finished = OnFlashFinishWrite();
                            SetCurrentReceiveMode(DEFAULT);
                            EnqueueAck(finished);
                        } else {
                            EnqueueAck(true);
                        }
                    } else {
                        SetCurrentReceiveMode(DEFAULT);
                        EnqueueAck(false);
                    }
                } else {
                    SetCurrentReceiveMode(DEFAULT);
                    EnqueueAck(false);
                }
            } else {
                SetCurrentReceiveMode(DEFAULT);
                EnqueueAck(false);
            }
        } break;

        // Режим выгрузки списка слотов Flash (0xB1) и выбора слота (0xB2)
        case UPLOAD_CATALOG: {
            // Запрос очередного слота: [0xAA, 0xB1, 0x06]
            if (rxBuffer.size() == 3 && rxBuffer[1] == 0xB1 && rxBuffer[2] == EndByte) {
                SlotDescriptor desc{};
                if (OnFlashReadSlotDescriptor(_catalogNextSlotIndex, desc)) {
                    // Отправляем 17 байт: [0xAA, 1Б марка, 8Б модель, 7Б резерв]
                    PacketBuffer entry;
                    entry.resize(17, 0x00);
                    entry[0] = StartByte;
					entry[1] = desc.makeCode;
					std::memcpy(&entry[2], desc.model, sizeof(desc.model));
					// Байты 10..13: 4-байтовый UID (Big-Endian)
					entry[10] = static_cast<uint8_t>((desc.uid >> 24) & 0xFF);
					entry[11] = static_cast<uint8_t>((desc.uid >> 16) & 0xFF);
					entry[12] = static_cast<uint8_t>((desc.uid >> 8)  & 0xFF);
					entry[13] = static_cast<uint8_t>(desc.uid & 0xFF);
					// Байты 14..16: оставшиеся 3 резервных байта
					std::memcpy(&entry[14], desc.reserved, sizeof(desc.reserved));
                    EnqueueTxPacket(entry);

                    _catalogNextSlotIndex++;
                } else {
                    // Слоты во Flash закончились — отправляем ACK [0xAA, 0x00, 0x06]
                    EnqueueAck(true);
                }
            }
            // Выбор слота пользователем: [0xAA, 0xB2, SlotH, SlotL, 0x06]
            else if (rxBuffer.size() >= 5 && rxBuffer[1] == 0xB2 && rxBuffer[4] == EndByte) {
				uint16_t selectedSlot = (static_cast<uint16_t>(rxBuffer[2]) << 8) | rxBuffer[3];
				uint16_t fileSize = OnFlashOpenSlotForRead(selectedSlot);
				if (fileSize > 0) {
					_txFileSize = fileSize;
					_txTotalPackets = (fileSize + PayloadSize - 1) / PayloadSize;
					_txNextPacketIndex = 0;
					SetCurrentReceiveMode(UPLOAD_FILE);
					EnqueueUploadHeader(_txFileSize, _txTotalPackets);
				} else {
					SetCurrentReceiveMode(DEFAULT);
					EnqueueAck(false);
				}
			} 
			 // Удаление слота пользователем: [0xAA, 0xB3, SlotH, SlotL, 0x06]
            else if (rxBuffer.size() >= 5 && rxBuffer[1] == 0xB3 && rxBuffer[4] == EndByte) {
                uint16_t selectedSlot = (static_cast<uint16_t>(rxBuffer[2]) << 8) | rxBuffer[3];
                bool deleted = OnFlashDeleteSlot(selectedSlot);
                SetCurrentReceiveMode(DEFAULT);
                EnqueueAck(deleted);
            } else {
                SetCurrentReceiveMode(DEFAULT);
                EnqueueAck(false);
            }
		} break;
		// Режим пошаговой передачи 64-байтовых пакетов файла в ПК после каждого ACK
		case UPLOAD_FILE: {
			if (rxBuffer.size() == 3 && rxBuffer[1] == 0x00 && rxBuffer[2] == EndByte) {
				if (_txNextPacketIndex < _txTotalPackets) {
					EnqueueNextFilePacket();
				} else {
					// ПК прислал финальный ACK за последний пакет
					SetCurrentReceiveMode(DEFAULT);
				}
			} else {
				SetCurrentReceiveMode(DEFAULT);
			}
		} break;
		default: {
			SetCurrentReceiveMode(DEFAULT);
		} break;
	}
}

bool CDCProtocolTransceiver::OnFlashPrepareWrite(uint16_t fileSize, uint16_t totalPackets) {
    uint32_t uid = _fileUidGenerator.GetNewUid();
    while (uid == 0 || !_noFsStorage.IsUniqueUid(uid)) {
        uid = _fileUidGenerator.GetNewUid();
    }
    if (_noFsStorage.StartNewCfgRecord(uid, fileSize) != 0) {
        return false;
    }
    return true; 
}

bool CDCProtocolTransceiver::OnFlashWriteChunk(uint16_t packetIndex, const uint8_t* data, uint8_t len) {
	if (_noFsStorage.WriteCfgRecordNextPart(const_cast<uint8_t*>(data), len) != 0) {
		return false;
	}
	return true; 
}

bool CDCProtocolTransceiver::OnFlashFinishWrite() { 
	return true; 
}

bool CDCProtocolTransceiver::OnFlashReadSlotDescriptor(uint16_t slotIndex, SlotDescriptor& outDesc) {
	uint32_t uidsNumber = _noFsStorage.GetNumberOfUids();
    if (slotIndex >= uidsNumber) {
        return false;
    }
    uint32_t uid = _noFsStorage.GetUidByIndex(slotIndex);
    if (uid == 0) {
        return false;
    }
    outDesc.makeCode = _noFsStorage.GetCarNameBySlotIndex(slotIndex);
    _noFsStorage.GetCarModelNameBySlotIndex(slotIndex, outDesc.model);
    outDesc.uid = uid;
    return true;
}

uint16_t CDCProtocolTransceiver::OnFlashOpenSlotForRead(uint16_t slotIndex) { 
	return _noFsStorage.StartNewCfgRead(_noFsStorage.GetUidByIndex(slotIndex)); 
}

bool CDCProtocolTransceiver::OnFlashDeleteSlot(uint16_t slotIndex) {
	if(_noFsStorage.DeleteRecord(_noFsStorage.GetUidByIndex(slotIndex)) != 0) {
		return false;
	}
	return true;
}
   
bool CDCProtocolTransceiver::OnFlashReadChunk(uint32_t offset, uint8_t* outData, uint8_t len) {
	if(_noFsStorage.ReadCfgRecordNextPart(outData, len) != 0) {
		return false;
	}
	return true; 
}

void CDCProtocolTransceiver::PushToRxQueueFromUart(const uint8_t* data, uint32_t len) {
    if (data == nullptr || len == 0) {
        return;
    }
    _activeChannel = CHANNEL_UART;

    uint32_t copyLen = (len > MaxPacketSize) ? MaxPacketSize : len;
    PacketBuffer packet;
    packet.resize(copyLen);
    std::memcpy(packet.data(), data, copyLen);

    taskENTER_CRITICAL();
    if (!_rxQueue.full()) {
        _rxQueue.push(packet);
    }
    taskEXIT_CRITICAL();
}