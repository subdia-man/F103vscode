#pragma once

#include "IOBDIIInterfaceRespondent.hpp"
#include "MCP2515CAN.hpp"

#define ORDINARY_CAN_MSG_SIZE 8

class OBDIICanInterfaceRespondent : IOBDIIInterfaceRespondent {

	uint8_t _responseMsgBuffer[ORDINARY_CAN_MSG_SIZE];
	obdPids_t obdPidsAndServices;

	public:
		OBDIICanInterfaceRespondent() = default;

		void Init();
		uint8_t* RecognizeRequestAndGetResponse(uint8_t* data, uint8_t size);
	private:
		IOBDIIInterfaceRespondent::ObdRequest GetRequestFromRawData(uint8_t* data);
		void FormResponse(IOBDIIInterfaceRespondent::ObdRequest request, uint8_t* bufferForResponse);
		void FormResponseMessage(IOBDIIInterfaceRespondent::OdbServices, uint32_t data, uint8_t* buffer);
};
