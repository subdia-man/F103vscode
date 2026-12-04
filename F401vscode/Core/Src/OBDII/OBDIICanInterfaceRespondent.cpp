#include "OBDIICanInterfaceRespondent.hpp"

void OBDIICanInterfaceRespondent::Init() {
	//memset _responseMsgBuffer zeros
	//get data from file stub to obdPidsAndServices
	return;
}

uint8_t* OBDIICanInterfaceRespondent::RecognizeRequestAndGetResponse(uint8_t* data, uint8_t size) {
	ObdRequest obdRequest = GetRequestFromRawData(data);
	FormResponse(obdRequest, _responseMsgBuffer);
	return this->_responseMsgBuffer;
}

IOBDIIInterfaceRespondent::ObdRequest OBDIICanInterfaceRespondent::GetRequestFromRawData(uint8_t* data) {
	ObdRequest obdRequest = ObdRequest::Unknown;
	if (data[1] == 0x01 && data[2] == 0x00) {
		return ObdRequest::GetPidMask;
	} else if (data[1] == 0x01 && data[2] != 0x00) {
		uint8_t reqByte = data[2];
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

void OBDIICanInterfaceRespondent::FormResponse(IOBDIIInterfaceRespondent::ObdRequest request, 
												uint8_t* bufferForResponse) {
	switch(request) {
		case ObdRequest::Unknown:
		break;
        case ObdRequest::GetPidMask:
        break;
        case ObdRequest::GetMilDtc:
        break;
        case ObdRequest::GetFuelSystemStatus:
        break;
        case ObdRequest::GetCalcEngineLoad:
        break;
        case ObdRequest::GetCoolantTemp:
        break;
        case ObdRequest::GetStft:
        break;
        case ObdRequest::GetLtft:
        break;
        case ObdRequest::GetIntakeManifoldPressure:
        break;
        case ObdRequest::GetEngineSpeedRPM:
        break;
        case ObdRequest::GetVehicleSpeed:
        break;
        case ObdRequest::GetTimingAdvance:
        break;
        case ObdRequest::GetIntakeAirTemp:
        break;
        case ObdRequest::GetMaf:
        break;
        case ObdRequest::GetThrottlePosition:
        break;
        case ObdRequest::GetObdVehicleStandard:
        break;
        case ObdRequest::GetRunTimeSinceEngineStart:
        break;
        case ObdRequest::GetDistanceWithMil:
        break;
        case ObdRequest::GetFuelTankLevel:
        break;
        case ObdRequest::GetAbsoluteBarometricPress:
        break;
        case ObdRequest::GetControlModuleVoltage:
        break;
        case ObdRequest::GetAmbientAirTemperature:
        break;
        case ObdRequest::GetEngineOilTemperature:
        break;
	}
	return;
}

void OBDIICanInterfaceRespondent::FormResponseMessage(IOBDIIInterfaceRespondent::OdbServices, uint32_t data, uint8_t* buffer) {
	return;
}