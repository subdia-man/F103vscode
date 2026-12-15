#ifndef LCD_OUT_STATE_MACHINE_H
#define LCD_OUT_STATE_MACHINE_H

enum LcdOutState {
	Deinitted,
	SystemLoad,
	FilesView,
	FileDeleteModalView,
	SlotDetailsView,
	PidEditModalView,
	DtcListView,
	DtcAddModalView,
	VehicleInfoView,
	FreezeFrameView,
	DiagMonitorsView,
	MenuView,
	PassOut,
};

class LcdOutStateMachine {

	LcdOutState _currentState = Deinitted; 

public:

	LcdOutStateMachine() {}
	~LcdOutStateMachine() {}
	
	void SetState(LcdOutState state) {
		this -> _currentState = state;
	}

	LcdOutState GetState() {
		return this -> _currentState;
	}
};

#endif