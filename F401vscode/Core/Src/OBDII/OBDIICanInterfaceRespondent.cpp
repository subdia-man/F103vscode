#include <string.h>
#include "OBDIICanInterfaceRespondent.hpp"

uint8_t* OBDIICanInterfaceRespondent::RecognizeRequestAndGetResponse(uint8_t* data, uint8_t size) {
	ObdRequest obdRequest = GetRequestFromRawData(data);
	memset(_responseMsgBuffer, 0, ORDINARY_CAN_MSG_SIZE);
	FormResponse(obdRequest, data[FRAME_REQUEST_AND_RESPONSE_SERVICE_CELL], 
		data[FRAME_REQUEST_AND_RESPONSE_PID_CELL], _responseMsgBuffer);
	return this->_responseMsgBuffer;
}

OBDIICanInterfaceRespondent::ObdRequest OBDIICanInterfaceRespondent::GetRequestFromRawData(uint8_t* data) {
	ObdRequest obdRequest = ObdRequest::Unknown;
	if (data[FRAME_REQUEST_AND_RESPONSE_SERVICE_CELL] == SHOW_CURRENT_DATA && 
		data[FRAME_REQUEST_AND_RESPONSE_PID_CELL] == 0x00) {
		return ObdRequest::GetPidMask;
	} else if (data[FRAME_REQUEST_AND_RESPONSE_SERVICE_CELL] == SHOW_CURRENT_DATA && 
				data[FRAME_REQUEST_AND_RESPONSE_PID_CELL] != 0x00) {
		uint8_t reqByte = data[FRAME_REQUEST_AND_RESPONSE_PID_CELL];
		switch(reqByte) {
			case 0x01:
			obdRequest = ObdRequest::GetMilDtc;
			break;
			case 0x03:
			obdRequest = ObdRequest::GetFuelSystemStatus;
			break;
			case 0x04:
			obdRequest = ObdRequest::GetCalcEngineLoad;
			break;
			case 0x05:
			obdRequest = ObdRequest::GetCoolantTemp;
			break;
			case 0x06:
			obdRequest = ObdRequest::GetStft;
			break;
			case 0x07:
			obdRequest = ObdRequest::GetLtft;
			break;
			case 0x0B:
			obdRequest = ObdRequest::GetIntakeManifoldPressure;
			break;
			case 0x0C:
			obdRequest = ObdRequest::GetEngineSpeedRPM;
			break;
			case 0x0D:
			obdRequest = ObdRequest::GetVehicleSpeed;
			break;
			case 0x0E:
			obdRequest = ObdRequest::GetTimingAdvance;
			break;
			case 0x0F:
			obdRequest = ObdRequest::GetIntakeAirTemp;
			break;
			case 0x10:
			obdRequest = ObdRequest::GetMaf;
			break;
			case 0x11:
			obdRequest = ObdRequest::GetThrottlePosition;
			break;
			case 0x1C:
			obdRequest = ObdRequest::GetObdVehicleStandard;
			break;
			case 0x1F:
			obdRequest = ObdRequest::GetRunTimeSinceEngineStart;
			break;
			case 0x21:
			obdRequest = ObdRequest::GetDistanceWithMil;
			break;
			case 0x2F:
			obdRequest = ObdRequest::GetFuelTankLevel;
			break;
			case 0x33:
			obdRequest = ObdRequest::GetAbsoluteBarometricPress;
			break;
			case 0x42:
			obdRequest = ObdRequest::GetControlModuleVoltage;
			break;
			case 0x46:
			obdRequest = ObdRequest::GetAmbientAirTemperature;
			break;
			case 0x5C:
			obdRequest = ObdRequest::GetEngineOilTemperature;
			break;
			default:
			obdRequest = ObdRequest::Unknown;
			break;
		}
	}
	return obdRequest;
}

void OBDIICanInterfaceRespondent::FormResponse(OBDIICanInterfaceRespondent::ObdRequest request, uint8_t service, 
												uint8_t rawRequest, uint8_t* bufferForResponse) {
	switch(request) {
		case ObdRequest::Unknown:
		break;
        case ObdRequest::GetPidMask:
        	
        	uint8_t pidMaskData[4];
        	pidMaskData[0] = _pidsMask >> 24;
        	pidMaskData[1] = _pidsMask >> 16;
        	pidMaskData[2] = _pidsMask >> 8;
        	pidMaskData[3] = _pidsMask;

        	FormFrame(service, rawRequest, pidMaskData, sizeof(_pidsMask), _responseMsgBuffer);
        break;
        case ObdRequest::GetMilDtc:
        case ObdRequest::GetFuelSystemStatus:
        case ObdRequest::GetCalcEngineLoad:
        case ObdRequest::GetCoolantTemp:
        case ObdRequest::GetStft:
        case ObdRequest::GetLtft:
        case ObdRequest::GetIntakeManifoldPressure:
        case ObdRequest::GetEngineSpeedRPM:
        case ObdRequest::GetVehicleSpeed:
        case ObdRequest::GetTimingAdvance:
        case ObdRequest::GetIntakeAirTemp:
        case ObdRequest::GetMaf:
        case ObdRequest::GetThrottlePosition:
        case ObdRequest::GetObdVehicleStandard:
        case ObdRequest::GetRunTimeSinceEngineStart:
        case ObdRequest::GetDistanceWithMil:
        case ObdRequest::GetFuelTankLevel:
        case ObdRequest::GetAbsoluteBarometricPress:
        case ObdRequest::GetControlModuleVoltage:
        case ObdRequest::GetAmbientAirTemperature:
        case ObdRequest::GetEngineOilTemperature:
        	if (_obdPidsAndServices.obdServices[SHOW_CURRENT_DATA].pids[rawRequest].isEnabled) {
        			FormFrame(service, rawRequest, (uint8_t*)&_obdPidsAndServices.obdServices[SHOW_CURRENT_DATA].pids[rawRequest].value, 
        				sizeof(_obdPidsAndServices.obdServices[SHOW_CURRENT_DATA].pids[rawRequest].value), _responseMsgBuffer);
        	}
        break;
	}
	return;
}

void OBDIICanInterfaceRespondent::FormFrame(uint8_t service, uint8_t rawRequest, uint8_t* data, uint8_t dataSize, uint8_t* buffer) {
	uint8_t response = service + ECU_ANSWER_TO_SERVICE_CODE_ADDITION;
	buffer[FRAME_REQUEST_AND_RESPONSE_SERVICE_CELL] = response;
	buffer[FRAME_REQUEST_AND_RESPONSE_PID_CELL] = rawRequest;
	uint8_t dataToCopy = GetSizeOfMeaningfulData(data, dataSize);
	memcpy(&buffer[FRAME_DATA_CELL], data, dataSize); //only data
	if (rawRequest == 0x00) {
		buffer[FRAME_DATA_SIZE_CELL] = 0x06;
		return;
	}
	buffer[FRAME_DATA_SIZE_CELL] = dataToCopy + 2; //plus response and request too
	return;
}

uint8_t OBDIICanInterfaceRespondent::GetSizeOfMeaningfulData(uint8_t* buffer, uint8_t howMuchBytesToCheck) {
	uint8_t last = 0;
    for (uint8_t i = 0; i < howMuchBytesToCheck; i++) {
        if (buffer[i] > 0) {
            last = i;
        }
    }
    return last + 1; // длина до последнего ненулевого включительно
}

void OBDIICanInterfaceRespondent::Init() {
	memset(_responseMsgBuffer, 0, ORDINARY_CAN_MSG_SIZE);
	//assignment values to obdPidsAndServices
	_obdPidsAndServices.obdServices[SHOW_CURRENT_DATA].number = SHOW_CURRENT_DATA;
	for (uint8_t i = 0; i < PIDS_IN_SERVICE; i++) {
		_obdPidsAndServices.obdServices[SHOW_CURRENT_DATA].pids[i].id = i;
		if (i == ENGINE_COOLANT_TEMPERATURE) {
			_obdPidsAndServices.obdServices[SHOW_CURRENT_DATA].pids[i].value = 130;
			_obdPidsAndServices.obdServices[SHOW_CURRENT_DATA].pids[i].isEnabled = true;
		} else if (i == ENGINE_SPEED_RPM) {
			_obdPidsAndServices.obdServices[SHOW_CURRENT_DATA].pids[i].value = 255;
			_obdPidsAndServices.obdServices[SHOW_CURRENT_DATA].pids[i].value = 
			_obdPidsAndServices.obdServices[SHOW_CURRENT_DATA].pids[i].value << 8;
			_obdPidsAndServices.obdServices[SHOW_CURRENT_DATA].pids[i].value |= 44;
			_obdPidsAndServices.obdServices[SHOW_CURRENT_DATA].pids[i].isEnabled = true;
		} else if (i == VEHICLE_SPEED) {
			_obdPidsAndServices.obdServices[SHOW_CURRENT_DATA].pids[i].value = 120;
			_obdPidsAndServices.obdServices[SHOW_CURRENT_DATA].pids[i].isEnabled = true;
		} else if (i == INTAKE_AIR_TEMPERATURE) {
			_obdPidsAndServices.obdServices[SHOW_CURRENT_DATA].pids[i].value = 60;
			_obdPidsAndServices.obdServices[SHOW_CURRENT_DATA].pids[i].isEnabled = true;
		}
		
	}
	_pidsMask = GetPidsMask();
	return;
}

bool OBDIICanInterfaceRespondent::IsConnected() {
	return _isConnected;
}

void OBDIICanInterfaceRespondent::SetConnected(bool isConnected) {
	_isConnected = isConnected;
	return;
}

uint32_t OBDIICanInterfaceRespondent::GetPidsMask() {
	uint32_t pidsMask = 0;
	for (uint8_t i = 0; i < 32; i++) {
		if (_obdPidsAndServices.obdServices[SHOW_CURRENT_DATA].pids[i].isEnabled) {
			pidsMask |= 0x01;
		}
		pidsMask = pidsMask << 0x01;
	}
	return pidsMask;
}