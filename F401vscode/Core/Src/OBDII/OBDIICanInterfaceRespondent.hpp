#pragma once

#include "IOBDIIInterfaceRespondent.hpp"
#include "MCP2515CAN.hpp"

#define ORDINARY_CAN_MSG_SIZE 8

class OBDIICanInterfaceRespondent : IOBDIIInterfaceRespondent {

	uint8_t _responseMsgBuffer[ORDINARY_CAN_MSG_SIZE];
	uint32_t _pidsMask = 0;
	obdPids_t _obdPidsAndServices;
	bool _isConnected = false;

	public:
		OBDIICanInterfaceRespondent() = default;

		void Init();
		uint8_t* RecognizeRequestAndGetResponse(uint8_t* data, uint8_t size);
		bool IsConnected();
		void SetConnected(bool isConnected);
		
	private:
		OBDIICanInterfaceRespondent::ObdRequest GetRequestFromRawData(uint8_t* data);
		void FormResponse(OBDIICanInterfaceRespondent::ObdRequest request, uint8_t service, 
			uint8_t rawRequest, uint8_t* bufferForResponse);
		void FormFrame(uint8_t service, uint8_t rawRequest, uint8_t* data, uint8_t dataSize, uint8_t* buffer);
		uint32_t GetPidsMask();
		uint8_t GetSizeOfMeaningfulData(uint8_t* buffer, uint8_t howMuchBytesToCheck);
};
