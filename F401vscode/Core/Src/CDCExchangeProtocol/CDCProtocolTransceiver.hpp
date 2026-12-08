#ifndef CDCPROTOCOLTRANSCEIVER_H
#define CDCPROTOCOLTRANSCEIVER_H

#include "ICDCProtocolTransceiver.hpp"
#include "Instances.hpp"
#include "LcdOutStateMachine.hpp"
#include "Common.h"
#include "FileUIDGenerator.hpp"
#include "NoFsStorage.hpp"
#include "etl/queue.h"

extern "C" {
	#include "usbd_cdc_if.h"	
}

typedef struct {
	uint16_t packetsNum = 0;
	uint16_t fileSize = 0;
	uint8_t payloadSize = 0;
	uint16_t currentPacketNum = 0;
} ReceiveSession_t;

class CDCStateMachine;

class CDCProtocolTransceiver : public ICDCProtocolTransceiver {

	CDCStateMachine _cdcStateMachine;
	CDCProtocolFormer _cdcProtocolFormer;
	
	uint16_t _cfgFileSize = 0; //bytes
	uint8_t _cfgFilePacketSize = 0; //bytes
	uint16_t _cfgFilePacketsNum = 0;
	uint16_t _lastPacketNum = 0;
	etl::array<uint8_t, DATA_FRAME_MAX_LENGTH> _txrxBuffer;
	etl::queue<etl::array<uint8_t, DATA_FRAME_MAX_LENGTH>, 64> _rxTransceiverQueue;
	etl::queue<etl::array<uint8_t, DATA_FRAME_MAX_LENGTH>, 64> _txTransceiverQueue;

	bool _isConnected = false;
	ReceiveSession_t _rcvSession;

public:
	
	CDCProtocolTransceiver() {}
	~CDCProtocolTransceiver() {}
	int8_t Process();
	int8_t CfgFileReceiveProcessingStep();
	int8_t Receive();
	int8_t Transmit();
	int8_t StoreMsgToIncoming(etl::array<uint8_t, DATA_FRAME_MAX_LENGTH> packet);
	int8_t StoreMsgToOutgoing(etl::array<uint8_t, DATA_FRAME_MAX_LENGTH> packet);
	void ExtractPacketDataFromCmd(uint8_t* buf);

	CDCState GetStateOfTheStateMachine() {
		return _cdcStateMachine.GetState();
	}

private:
	uint8_t HandleFree();
	uint8_t HandleCommandAwaiting();
	uint8_t HandleFileMetaDataReceiving();
	uint8_t HandleFileReceiving();
	uint8_t HandleFileTransmitting();
	uint8_t HandleFileInfoTransmitting();
	int8_t Receive(uint8_t* buf, uint32_t size);
	int8_t Transmit(uint8_t* buf, size_t size);

	void DeleteRcvSession() {
		memset(&_rcvSession, 0, sizeof(ReceiveSession_t));
	}
};

#endif