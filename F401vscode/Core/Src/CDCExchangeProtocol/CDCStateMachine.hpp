#ifndef ICDCSTATE_MACHINE_H
#define ICDCSTATE_MACHINE_H

enum CDCState {
	CDCDisconnected,
	CDCFree,
	CDCCommandAwaiting,
	CDCFilesInfoTransmitting,
	CDCFileMetaDataReceiving,
	CDCFileReceiving,
	CDCFileReceivingFinished,
	CDCFileMetaDataTransmitting,
	CDCFileTransmitting
};


class CDCStateMachine {

CDCState currentState = CDCDisconnected; 

public:

	CDCStateMachine() {
		currentState = CDCFree;
	}
	~CDCStateMachine() {} 
	
	void SetState(CDCState state) {
		this -> currentState = state;
	}

	CDCState GetState() {
		return this -> currentState;
	}
};

#endif