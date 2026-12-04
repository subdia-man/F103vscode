
#include <cstdint>
#include "OBDDataFileStub.hpp"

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
};