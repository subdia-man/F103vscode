#pragma once

#include <cstdint>
#include "OBDIIPidsDefinitions.hpp"
#include "OBDDataFileStub.hpp"


#define OBD_SERVICES_NUMBER                 10
#define PIDS_IN_SERVICE                     64

#define ECU_ANSWER_TO_SERVICE_CODE_ADDITION         0x40
#define FRAME_DATA_SIZE_CELL                        0x00
#define FRAME_REQUEST_AND_RESPONSE_SERVICE_CELL     0x01
#define FRAME_REQUEST_AND_RESPONSE_PID_CELL         0x02
#define FRAME_DATA_CELL                             0x03


#define REQUEST_OUT_OF_RANGE                0x31
#define SUBFUNCTION_NOT_SUPPORTED           0x12
#define SERVICE_NOT_SUPPORTED               0x11

enum RadioConnectionDataSource {
    NotConnected = 0,
    CAN,
    Kline,
    Bluetooth,
    USB
};

enum ConnectionFlags : uint8_t {
    CONN_NONE  = 0,
    CONN_USB   = (1 << 0), // 0x01
    CONN_CAN   = (1 << 1), // 0x02
    CONN_KLINE = (1 << 2), // 0x04
    CONN_BLE   = (1 << 3), // 0x08
    CONN_WIFI  = (1 << 4)  // 0x10
};

typedef struct {
	uint8_t id = 0;
	uint32_t value = 0;
    bool isEnabled = false;
} pid_t;

typedef struct {
	uint8_t number = 0;
	pid_t pids[PIDS_IN_SERVICE];
} obdService_t;

typedef struct {
	obdService_t obdServices[OBD_SERVICES_NUMBER];
} obdPids_t;

class IOBDIIInterfaceRespondent {

public:
	virtual ~IOBDIIInterfaceRespondent() = default;
	virtual void Init() = 0;
	virtual uint8_t* RecognizeRequestAndGetResponse(uint8_t* data, uint8_t size) = 0;

	enum class ObdRequest {
        Unknown,
        TestCheckLine,					//0x02 0x01 0x00
        GetPidMask,						//0x02 0x01 0x00
        GetMilDtc,						//0x02 0x01 0x01
        GetFuelSystemStatus, 			//0x02 0x01 0x03
        GetCalcEngineLoad,				//0x02 0x01 0x04
        GetCoolantTemp,					//0x02 0x01 0x05
        GetStft,						//0x02 0x01 0x06
        GetLtft,						//0x02 0x01 0x07
        GetIntakeManifoldPressure,		//0x02 0x01 0x0B
        GetEngineSpeedRPM,				//0x02 0x01 0x0C
        GetVehicleSpeed,				//0x02 0x01 0x0D
        GetTimingAdvance,				//0x02 0x01 0x0E
        GetIntakeAirTemp,				//0x02 0x01 0x0F
        GetMaf,							//0x02 0x01 0x10
        GetThrottlePosition,			//0x02 0x01 0x11
        GetObdVehicleStandard,			//0x02 0x01 0x1C
        GetRunTimeSinceEngineStart,		//0x02 0x01 0x1F
        GetDistanceWithMil,				//0x02 0x01 0x21
        GetFuelTankLevel,				//0x02 0x01 0x2F
        GetAbsoluteBarometricPress,		//0x02 0x01 0x33
        GetControlModuleVoltage,		//0x02 0x01 0x42
        GetAmbientAirTemperature,		//0x02 0x01 0x46
        GetEngineOilTemperature,		//0x02 0x01 0x5C
    };

    enum class ObdRsponse {
        ParameterNotSupported,
        Connecting,
        Connected
    };

    enum class OdbServices {
    	ShowCurrentData = 0x01,					//1
    	ShowFreezeFrameData,					//2
    	ShowStoredDiagnosticTroubleCodes,		//3
    	ClearDiagnosticTroubleCodes,			//4
    	TestResultsOxygenSensorMonitoring,		//5
    	TestResultsOtherSystemMonitoring,		//6
    	ShowPendingDiagnosticTroubleCodes,		//7
    	ControlOperationOfOnboardComponent,		//8
    	RequestVehicleInformation,				//9
    	PermanentDiagnosticTroubleCodes			//10
    };
};