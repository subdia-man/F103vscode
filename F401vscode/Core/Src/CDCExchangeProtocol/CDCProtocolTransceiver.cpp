
#include "CDCProtocolTransceiver.hpp"

extern "C" {
	extern uint8_t cdc_global_rx_buffer[68];
	extern uint32_t cdc_global_rx_length;
	extern void cdc_is_something_received_flag_reset();
	extern bool is_cdc_something_received_flag_set();
}

extern NoFsStorage _noFsStorage;
extern FileUIDGenerator _fileUidGenerator;
extern LcdOutStateMachine _lcdStateMachine;

int8_t CDCProtocolTransceiver::Process() {
	switch (_cdcStateMachine.GetState()) {
		case CDCState::CDCFree:
			HandleFree();
		return RES_OK; 
		case CDCState::CDCCommandAwaiting:
			HandleCommandAwaiting();
		break;
		case CDCState::CDCFileMetaDataReceiving:
			HandleFileMetaDataReceiving();
		break;
		case CDCState::CDCFileReceiving:
			CfgFileReceiveProcessingStep();
		break;
		case CDCState::CDCFileReceivingFinished:
			DeleteRcvSession();
			_lcdStateMachine.SetState(LcdOutState::FilesView);
			_cdcStateMachine.SetState(CDCCommandAwaiting);
		break;
		case CDCState::CDCFileMetaDataTransmitting:
		break;
		case CDCState::CDCFileTransmitting:
		//form packet
		//transmit
		break;
		case CDCState::CDCFilesInfoTransmitting:
		break;
		default:
		break;
	}
	return RES_OK;
}

uint8_t CDCProtocolTransceiver::HandleFree() {
	if (!_rxTransceiverQueue.empty()) {
		if (_cdcProtocolFormer.IsItAckFrame(&_rxTransceiverQueue.front().at(0))) {
			_cdcProtocolFormer.FormOkFrame(_txrxBuffer.begin());
			_txTransceiverQueue.push(_txrxBuffer);
			_isConnected = true;
			_cdcStateMachine.SetState(CDCCommandAwaiting);
		}
		_rxTransceiverQueue.pop();
	}
	return RES_OK;
}

uint8_t CDCProtocolTransceiver::HandleCommandAwaiting() {
	//check incoming queue for something received
	if (!_rxTransceiverQueue.empty()) {
		//is this the command?
		if (_cdcProtocolFormer.IsItCommand(_rxTransceiverQueue.front().at(CDC_PROTOCOL_CMD_PLACE))) {
			if (_cdcProtocolFormer.GetCommandFromFrame(_rxTransceiverQueue.front()) == 
				CDCCommands::SendConfig) {
				_cdcProtocolFormer.FormOkFrame(_txrxBuffer.begin());
				_txTransceiverQueue.push(_txrxBuffer);
				//send config transmittion command
				//pack data and send
				_cdcStateMachine.SetState(CDCFileMetaDataReceiving);
			}
			else if (_cdcProtocolFormer.GetCommandFromFrame(_rxTransceiverQueue.front()) == 
				CDCCommands::CatchConfig) {
				ExtractPacketDataFromCmd(_rxTransceiverQueue.front().begin());
				_cdcProtocolFormer.FormOkFrame(_txrxBuffer.begin());
				_txTransceiverQueue.push(_txrxBuffer);
				_cdcStateMachine.SetState(CDCFileMetaDataTransmitting);
			}
		}
		_rxTransceiverQueue.pop(); //if received data is the cmd, handle it; if not - just ignore and delete from queue
	}
	return RES_OK;
}

uint8_t CDCProtocolTransceiver::HandleFileMetaDataReceiving() {
	if (!_rxTransceiverQueue.empty()) {
			uint8_t buf[8];
			memcpy(buf, &_rxTransceiverQueue.front().at(0), 8);

			_rcvSession.packetsNum = buf[5];
			_rcvSession.packetsNum = _rcvSession.packetsNum << 8;
			_rcvSession.packetsNum |= buf[6];
			_rcvSession.fileSize = buf[2];
			_rcvSession.fileSize = _rcvSession.fileSize << 8;
			_rcvSession.fileSize |= buf[3];
			_rcvSession.payloadSize = buf[4] - 4;
			//_noFsStorage.StartNewCfgRecord(_fileUidGenerator.GetNewUid(), _rcvSession.fileSize);
			_cdcProtocolFormer.FormOkFrame(_txrxBuffer.begin());
			_txTransceiverQueue.push(_txrxBuffer);
			_cdcStateMachine.SetState(CDCFileReceiving);
			_rxTransceiverQueue.pop();
		}
	return RES_OK;
}

uint8_t CDCProtocolTransceiver::HandleFileReceiving() {
	return RES_OK;
}

uint8_t CDCProtocolTransceiver::HandleFileTransmitting() {
	return RES_OK;
}

uint8_t CDCProtocolTransceiver::HandleFileInfoTransmitting() {
	return RES_OK;
}

int8_t CDCProtocolTransceiver::CfgFileReceiveProcessingStep() {
	if (!_rxTransceiverQueue.empty()) {
		etl::array<uint8_t, DATA_FRAME_MAX_LENGTH> packet = _rxTransceiverQueue.front();
		uint16_t currentPacketNum = packet.at(CDC_PROTOCOL_CFG_FILE_PACKET_NUM0) << 8 | packet.at(CDC_PROTOCOL_CFG_FILE_PACKET_NUM1);
		if (currentPacketNum != (_rcvSession.currentPacketNum++)) {
			return RES_FAIL;
		}
		//_noFsStorage.WriteCfgRecordNextPart(&packet.at(3), _rcvSession.payloadSize);
		HAL_Delay(100);
		_cdcProtocolFormer.FormOkFrame(_txrxBuffer.begin());
		_txTransceiverQueue.push(_txrxBuffer);
		_rcvSession.currentPacketNum = currentPacketNum;
		_rxTransceiverQueue.pop();
		if (_rcvSession.currentPacketNum == _rcvSession.packetsNum - 1) {
			_cdcStateMachine.SetState(CDCFileReceivingFinished);
		}
	}
	return RES_OK;
}

void CDCProtocolTransceiver::ExtractPacketDataFromCmd(uint8_t* buf) {
	etl::array<uint8_t, DATA_FRAME_MAX_LENGTH> arr;
	memcpy(arr.begin(), buf, DATA_FRAME_MAX_LENGTH);
	_cfgFileSize = arr.at(CDC_PROTOCOL_CFG_FILE_VAL_PLACE0) << 8 | arr.at(CDC_PROTOCOL_CFG_FILE_VAL_PLACE1);
	_cfgFilePacketSize = arr.at(CDC_PROTOCOL_CFG_FILE_PACKET_SIZE);
	_cfgFilePacketsNum = arr.at(CDC_PROTOCOL_CFG_FILE_PACKETS_NUM0) << 8 | arr.at(CDC_PROTOCOL_CFG_FILE_PACKETS_NUM1);
	return;
}

int8_t CDCProtocolTransceiver::StoreMsgToIncoming(etl::array<uint8_t, DATA_FRAME_MAX_LENGTH> packet) {
	_rxTransceiverQueue.push(packet);
	return RES_OK;
}

int8_t CDCProtocolTransceiver::StoreMsgToOutgoing(etl::array<uint8_t, DATA_FRAME_MAX_LENGTH> packet) {
	_txTransceiverQueue.push(packet);
	return RES_OK;
}

int8_t CDCProtocolTransceiver::Receive() {
	Receive(_txrxBuffer.begin(), 64);
	if (_txrxBuffer.at(0) != 0) {
		StoreMsgToIncoming(_txrxBuffer);
		return RES_OK;
	}
	return RES_FAIL;
}

int8_t CDCProtocolTransceiver::Transmit() {
	if (!_txTransceiverQueue.empty()) {
		etl::array<uint8_t, DATA_FRAME_MAX_LENGTH> arr = _txTransceiverQueue.front();
		Transmit(arr.begin(), DATA_FRAME_MAX_LENGTH);
		_txTransceiverQueue.pop();
	}
	return RES_OK;
}

int8_t CDCProtocolTransceiver::Receive(uint8_t* buf, uint32_t size) {
	if (is_cdc_something_received_flag_set()) {
		memcpy(buf, cdc_global_rx_buffer, cdc_global_rx_length);
		cdc_is_something_received_flag_reset();
	}
	return RES_OK;
}

int8_t CDCProtocolTransceiver::Transmit(uint8_t* buf, size_t size) {
	if (CDC_Transmit_FS(buf, (uint16_t) size) != USBD_OK) {
		return RES_FAIL;
	}
	return RES_OK;
}
