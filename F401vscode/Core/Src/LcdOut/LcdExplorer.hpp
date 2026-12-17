#ifndef LCD_EXPLORER_H
#define LCD_EXPLORER_H

#include <string>
#include "etl/map.h"
#include "ButtonControl.hpp"
#include "ButtonDrawerAnimator.hpp"
#include "ST7789vLcdDriver.hpp"
#include "LcdGraphics.h"
#include "LcdOutStateMachine.hpp"
#include "NoFsStorage.hpp"
#include "ObdIIProtocolArbiter.hpp"

class LcdKeyController;

#define INIT_LOAD_LINE_STARTX 				10 
#define INIT_LOAD_LINE_10_PERCENTS_ENDX 	40	//for start init
#define INIT_LOAD_LINE_30_PERCENTS_ENDX 	100	//for usb initted
#define INIT_LOAD_LINE_50_PERCENTS_ENDX 	160	//for noFS initted
#define INIT_LOAD_LINE_70_PERCENTS_ENDX 	220	//for CAN interface initted
#define INIT_LOAD_LINE_100_PERCENTS_ENDX 	310	//for initialization end  
#define INIT_LOAD_LINE_10_PERCENTS 			INIT_LOAD_LINE_10_PERCENTS_ENDX
#define INIT_LOAD_LINE_30_PERCENTS 			INIT_LOAD_LINE_30_PERCENTS_ENDX
#define INIT_LOAD_LINE_50_PERCENTS 			INIT_LOAD_LINE_50_PERCENTS_ENDX
#define INIT_LOAD_LINE_70_PERCENTS 			INIT_LOAD_LINE_70_PERCENTS_ENDX
#define INIT_LOAD_LINE_100_PERCENTS 		INIT_LOAD_LINE_100_PERCENTS_ENDX
#define INIT_LOAD_LINE_Y 					60
#define INIT_LOAD_LINE_WIDTH				10

#define FILE_VIEW_TABLE_HEADING_Y				16
#define FILE_VIEW_TABLE_FILE_NUMBER_COLUMN_X	8

#define FILE_VIEW_DATA_FIRST_LINE				Third
#define FILE_VIEW_DATA_FIRST_INDENT				2		
#define FILE_VIEW_FILE_NUMBER_COLUMN			0		

typedef struct {
	LCD_Line currentLine;
	LCD_Line selectedLine;
	uint8_t numberColumn;
	uint8_t fileNameColumn;
} FiesView_t;

extern LcdGraphics _lcdGraphics;
extern ButtonDrawerAnimator _ButtonDrawerAnimator;

enum class ModalButtonFocus : uint8_t {
	Cancel = 0, // По умолчанию безопасный фокус на Cancel
	Confirm = 1
};

class LcdExplorer {
	FiesView_t _filesView;
	LcdOutState _storedLcdMachineState = LcdOutState::Deinitted;
	LcdOutStateMachine* _lcdStateMachine;
	ObdIIProtocolArbiter* _arbiter;
	LcdKeyController* _keyController = nullptr;
	etl::map<LCD_Line, uint32_t, MAX_FILES_NUMBER> _screenRowObjects;
	volatile bool _needRedraw = false; //force screen redraw
	volatile bool _needStatusRedraw = false;
	ModalButtonFocus _modalFocus = ModalButtonFocus::Cancel;
	uint8_t _activeConnections = CONN_NONE;
	uint8_t _selectedSlotIndex = 0;   // Индекс выбранного слота (0 .. count - 1)
	uint8_t _scrollOffset = 0;        // Индекс первого видимого слота на экране
	volatile Button _pendingKey = Button::NoOne;
	uint8_t _selectedPidIndex = 0;
	uint8_t _pidScrollOffset = 0;

	char    _pidEditBuffer[12] = {0};
	uint8_t _pidEditLen = 0;
	bool    _pidEditNegative = false;
	bool    _isConfigDirty = false; // Флаг несохранённых в Flash изменений
	uint8_t _selectedDtcIndex = 0;
	uint8_t _dtcScrollOffset = 0;
	uint8_t _dtcSysIndex = 0;       // 0='P', 1='C', 2='B', 3='U'
	char    _dtcDigits[5] = {0};    // До 4 HEX-символов после буквы (например "0300")
	uint8_t _dtcDigitsLen = 0;
	uint8_t _selectedFfIndex = 0;
	uint8_t _ffScrollOffset = 0;
	LcdOutState _ffReturnState = LcdOutState::SlotDetailsView;

	uint8_t _dtcServiceTab = 0;     // 0 = Service 03 (Confirmed), 1 = Service 07 (Pending), 2 = Service 0A (Permanent)
	uint8_t _monServiceTab = 0;     // 0 = Service 05 (O2 Sensors), 1 = Service 06 (On-Board Monitors)
	uint8_t _selectedMonIndex = 0;
	uint8_t _monScrollOffset = 0;


	ST7789vLcdDriver _lcdDriver;

public:

	LcdExplorer(LcdOutStateMachine& lcdOutStateMachine) : _lcdStateMachine(&lcdOutStateMachine) {}
	~LcdExplorer() {}

	void SetArbiter(ObdIIProtocolArbiter& arbiter) {
		_arbiter = &arbiter;
	}
	void SetKeyController(LcdKeyController& controller) { _keyController = &controller; }

	void OnStorageUpdated();
	void Init();
	void ProcessLcdState();
	void WriteNewTextLine(uint8_t indentx, LCD_Line line, char* text);
	void OnModalNavToggle();     // Переключение фокуса Left <-> Right
	void OnModalConfirmPress();  // Нажатие OK в модальном окне

	void OnUsbConnectionChanged(bool isConnected);
	void SetConnectionFlag(ConnectionFlags flag, bool connected);

	void EnqueueKeyEvent(Button key) { _pendingKey = key; }
	void HandleKeyEvent(Button key);
	void RenderVisibleSlotCards();
	void ExecuteRemoteWebCmd(uint8_t cmd, uint16_t arg);

private:

	void LoadScreenView(LcdOutState state);

	void DrawScreenViewSystemInit();
	void DrawScreenViewFiles();
	void DrawFileDeleteModalView();

	void DrawFileViewTable();
	void DrawFileInfo(uint8_t number, std::string nameModel);

	std::string GetCarNameAndModel(uint8_t uidIndex);

	void DrawLoading(uint16_t percents);
	void DrawLoadingLine(uint16_t startx, uint16_t endx, uint8_t y);

	void DrawScreenSlotDetails();
	void RenderVisiblePidCards();
	void FormatPidHumanReadable(uint8_t pid, uint32_t rawVal, uint8_t len, 
		const char*& outName, char* outValBuf, size_t bufSize);
	void DrawScreenPidEditModal();
	void UpdateVisibleDynamicPidValues();
	void GetPidEditMeta(uint8_t pid, uint32_t rawVal, uint8_t len, const char*& outName, const char*& outUnit,
                    	int32_t& outCurPhys, int32_t& outMin, int32_t& outMax, bool& outAllowNegative);
	uint32_t ConvertPhysicalToRaw(uint8_t pid, int32_t physVal, uint8_t len);
	void DrawScreenDtcList();
	void RenderVisibleDtcCards();
	void DrawScreenDtcAddModal();
	void FormatDtcCode(uint16_t word, char* outCodeBuf, const char*& outDesc);
	uint16_t EncodeDtcInput() const;
	void DrawScreenVehicleInfo();

	//Service 02 view freeze frame
	void DrawScreenFreezeFrame();
	void RenderVisibleFreezeFrameCards();
	void DrawScreenDiagMonitors();
	void RenderVisibleMonitorCards();

};

#endif
