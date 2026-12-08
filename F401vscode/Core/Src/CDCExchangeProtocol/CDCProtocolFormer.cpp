#include "CDCProtocolFormer.hpp"



bool CDCProtocolFormer::IsItCommand(uint8_t cmd) {
	if ((cmd == CDCCommands::SendConfig) || (cmd == CDCCommands::CatchConfig) ||
		(cmd == CDCCommands::GetCfgFileByIndex) || (cmd == CDCCommands::GetTheNextCfgFileInfo)) {
		return true;
	}
	return false;
}

bool CDCProtocolFormer::IsItAckFrame(uint8_t* buf) {
	if ((buf[0] == 0xAA) && (buf[1] == 0x00) && (buf[2] == 0x06)) {
		return true;
	}
	return false;
}

CDCCommands CDCProtocolFormer::GetCommandFromFrame(etl::array<uint8_t, DATA_FRAME_MAX_LENGTH> frame) {
	if (frame.at(CDC_PROTOCOL_CMD_PLACE) == CDCCommands::SendConfig) {
		return CDCCommands::SendConfig;
	}
	else if (frame.at(CDC_PROTOCOL_CMD_PLACE) == CDCCommands::CatchConfig) {
		return CDCCommands::CatchConfig;
	} else if (frame.at(CDC_PROTOCOL_CMD_PLACE) == CDCCommands::GetCfgFileByIndex) {
		return CDCCommands::GetCfgFileByIndex;
	} else if (frame.at(CDC_PROTOCOL_CMD_PLACE) == CDCCommands::GetTheNextCfgFileInfo) {
		return CDCCommands::GetTheNextCfgFileInfo;
	}
	else return CDCCommands::Undefined;
}

void CDCProtocolFormer::FormOkFrame(uint8_t* buf) {
	memset(buf, 0, sizeof(uint8_t)*DATA_FRAME_MAX_LENGTH);
	buf[CDC_PROTOCOL_HEADER_PLACE] = CDC_PROTOCOL_HEADER;
	buf[CDC_PROTOCOL_RES_PLACE] = CDC_PROTOCOL_OK_RESULT;
	buf[CDC_PROTOCOL_ACK_PLACE] = CDC_PROTOCOL_ACK;
	return;
}

void CDCProtocolFormer::FormFailFrame(uint8_t* buf) {
	memset(buf, 0, sizeof(uint8_t)*DATA_FRAME_MAX_LENGTH);
	buf[CDC_PROTOCOL_HEADER_PLACE] = CDC_PROTOCOL_HEADER;
	buf[CDC_PROTOCOL_RES_PLACE] = CDC_PROTOCOL_FAIL_RESULT;
	buf[CDC_PROTOCOL_ACK_PLACE] = CDC_PROTOCOL_ACK;
	return;
}