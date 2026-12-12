
#include "LcdExplorer.hpp"
#include "CDCProtocolTransceiver.hpp"

#if (_W25QXX_USE_FREERTOS == 1)
#define LcdExplorerDelay(delay)   osDelay(delay)
#include "cmsis_os.h"
#else
#define LcdExplorerDelay(delay)   HAL_Delay(delay)
#endif

extern CDCProtocolTransceiver _cdcProtocolTransceiver;
extern NoFsStorage _noFsStorage;
extern MCP2515CAN _mcp2515Can;

void LcdExplorer::OnStorageUpdated() {
	_needRedraw = true;
    return;
}

void LcdExplorer::Init() {
	_lcdDriver.Init();
	memset (&_filesView, 0, sizeof(_filesView));
	_ButtonDrawerAnimator.Init();
	return;
}

void LcdExplorer::ProcessLcdState() {
	LcdOutState lcdMachineState = _lcdStateMachine->GetState(); 
	if (lcdMachineState != _storedLcdMachineState || _needRedraw) {
		_needRedraw = false;
		_storedLcdMachineState = lcdMachineState;
		LoadScreenView(lcdMachineState);
	}
	if (_needStatusRedraw) {
		_needStatusRedraw = false;
		if (_storedLcdMachineState == LcdOutState::FilesView) {
			_ButtonDrawerAnimator.DrawConnectionBadges(_activeConnections);
		}
	}
	if (_pendingKey != Button::NoOne) {
    	Button key = _pendingKey;
    	_pendingKey = Button::NoOne;
    	HandleKeyEvent(key);
	}
	return;
}

void LcdExplorer::LoadScreenView(LcdOutState state) {
	_lcdGraphics.ClearScreen();
	switch (state) {
		case LcdOutState::Deinitted:
		break;
		case LcdOutState::SystemLoad:
 			DrawScreenViewSystemInit();
		break;
		case LcdOutState::FilesView:
			DrawScreenViewFiles();
		break;
		case LcdOutState::FileDeleteModalView:
			DrawFileDeleteModalView();
		break;
		case LcdOutState::SlotDetailsView:
    		DrawScreenSlotDetails();
    	break;
		case LcdOutState::MenuView:
		break;
		case LcdOutState::PassOut:
		break;
		default:
			return;
		break;
	}
	return;
}

void LcdExplorer::RenderVisibleSlotCards() {
    uint8_t count = _noFsStorage.GetNumberOfUids();

    // Очищаем только среднюю зону карточек (y: 30 .. 198), не трогая шапку и подвал
    _lcdGraphics.FillRectangle(0, 30, ST7789_WIDTH, 169, UI_COLOR_BG_APP);

    if (count == 0) {
        _selectedSlotIndex = 0;
        _scrollOffset = 0;
        _lcdGraphics.SetTextPosition(Sixth, 12);
        _lcdGraphics.WriteString((char*)"No saved configs", UI_COLOR_TEXT_MUTED);
        return;
    }

    // Корректируем индекс и окно прокрутки (макс. 5 карточек на экране)
    if (_selectedSlotIndex >= count) {
        _selectedSlotIndex = count - 1;
    }
    if (_selectedSlotIndex < _scrollOffset) {
        _scrollOffset = _selectedSlotIndex;
    } else if (_selectedSlotIndex >= _scrollOffset + 5) {
        _scrollOffset = _selectedSlotIndex - 4;
    }

    uint32_t activeUid = _arbiter ? _arbiter->GetActiveUid() : 0;
	uint8_t visibleCount = ((count - _scrollOffset) > 5) ? 5 : (count - _scrollOffset);
	for (uint8_t i = 0; i < visibleCount; i++) {
		uint8_t realSlotIdx = _scrollOffset + i;
		uint32_t uid = _noFsStorage.GetFileUids().at(realSlotIdx);
		bool isSelected = (realSlotIdx == _selectedSlotIndex);
		bool isLoaded   = (activeUid != 0 && uid == activeUid);

		_ButtonDrawerAnimator.DrawSlotCard(
			i,
			realSlotIdx + 1,
			GetCarNameAndModel(realSlotIdx),
			uid,
			isSelected,
			isLoaded
		);
	}
}

void LcdExplorer::HandleKeyEvent(Button key) {
    if (key == Button::NoOne) return;

    uint8_t count = _noFsStorage.GetNumberOfUids();

    switch (_storedLcdMachineState) {
        case LcdOutState::FilesView: {
            if (count == 0) break;

            if (key == Button::ArrowUp) {
                _selectedSlotIndex = (_selectedSlotIndex > 0) ? (_selectedSlotIndex - 1) : (count - 1);
                RenderVisibleSlotCards();
            } else if (key == Button::ArrowDown) {
                _selectedSlotIndex = (_selectedSlotIndex + 1 < count) ? (_selectedSlotIndex + 1) : 0;
                RenderVisibleSlotCards();
            } else if (key == Button::Enter) {
                _ButtonDrawerAnimator.AnimateButton(_ButtonDrawerAnimator.GetLcdButtons().lcdViewButton);
                uint32_t uid = _noFsStorage.GetFileUids().at(_selectedSlotIndex);
                if (_arbiter && _arbiter->LoadConfigFromStorage(_noFsStorage, uid)) {
                    _selectedPidIndex = 0;
                    _pidScrollOffset = 0;
                    _lcdStateMachine->SetState(LcdOutState::SlotDetailsView);
                }
            } else if (key == Button::Escape) {
                _ButtonDrawerAnimator.AnimateButton(_ButtonDrawerAnimator.GetLcdButtons().lcdDeleteButton);
                _lcdStateMachine->SetState(LcdOutState::FileDeleteModalView);
            }
        } break;

        case LcdOutState::SlotDetailsView: {
            uint8_t pidCount = _arbiter ? _arbiter->GetActiveEntriesCount() : 0;
            if (key == Button::ArrowUp && pidCount > 0) {
                _selectedPidIndex = (_selectedPidIndex > 0) ? (_selectedPidIndex - 1) : (pidCount - 1);
                RenderVisiblePidCards();
            } else if (key == Button::ArrowDown && pidCount > 0) {
                _selectedPidIndex = (_selectedPidIndex + 1 < pidCount) ? (_selectedPidIndex + 1) : 0;
                RenderVisiblePidCards();
            } else if (key == Button::Enter || key == Button::Escape) {
                lcdButton backBtn = { 16, 303, 206, 233, UI_COLOR_ACCENT_CYAN, UI_COLOR_ACCENT_CYAN, (char*)"BACK TO SLOTS" };
                _ButtonDrawerAnimator.AnimateButton(backBtn);
                _lcdStateMachine->SetState(LcdOutState::FilesView);
            }
        } break;

        case LcdOutState::FileDeleteModalView: {
            if (key == Button::ArrowLeft || key == Button::ArrowRight) {
                OnModalNavToggle();
            } else if (key == Button::Enter) {
                if (_modalFocus == ModalButtonFocus::Confirm) {
                    _ButtonDrawerAnimator.AnimateButton(_ButtonDrawerAnimator.GetLcdButtons().lcdConfirmButton);
                    if (count > 0 && _selectedSlotIndex < count) {
                        uint32_t uid = _noFsStorage.GetFileUids().at(_selectedSlotIndex);
                        _noFsStorage.DeleteRecord(uid);
                    }
                } else {
                    _ButtonDrawerAnimator.AnimateButton(_ButtonDrawerAnimator.GetLcdButtons().lcdCancelButton);
                }
                _lcdStateMachine->SetState(LcdOutState::FilesView);
                _needRedraw = true;
            } else if (key == Button::Escape) {
                _ButtonDrawerAnimator.AnimateButton(_ButtonDrawerAnimator.GetLcdButtons().lcdCancelButton);
                _lcdStateMachine->SetState(LcdOutState::FilesView);
                _needRedraw = true;
            }
        } break;

        default:
            break;
    }
}


void LcdExplorer::DrawFileDeleteModalView() {
	_modalFocus = ModalButtonFocus::Cancel;
	_ButtonDrawerAnimator.DrawModal(_ButtonDrawerAnimator._fileDeleteModal);
	_ButtonDrawerAnimator.ChooseButton(_ButtonDrawerAnimator._fileDeleteModal.buttonRight); // Cancel в фокусе
	return;
}

void LcdExplorer::DrawScreenViewSystemInit() {
	const TickType_t usbTimeoutTicks = pdMS_TO_TICKS(2000);
	const TickType_t usbStartTick = xTaskGetTickCount();

	// 1. Заставка с названием устройства в стиле Studio (скруглённая карточка)
	_lcdGraphics.ClearScreen();
	_lcdGraphics.FillRoundRect(20, 70, ST7789_WIDTH - 40, 96, 8, UI_COLOR_BG_PANEL);
	_lcdGraphics.DrawRoundRect(20, 70, ST7789_WIDTH - 40, 96, 8, UI_COLOR_BORDER);

	uint16_t prevBg = _lcdGraphics.GetBackgroundColor();
	_lcdGraphics.SetBackgroundColor(UI_COLOR_BG_PANEL);
	_lcdGraphics.SetTextPosition(Sixth, 10);
	_lcdGraphics.WriteString((char*)"ECU OBD-II EMULATOR", UI_COLOR_ACCENT_CYAN);
	_lcdGraphics.SetTextPosition(Eighth, 13);
	_lcdGraphics.WriteString((char*)"Hardware v1.0", UI_COLOR_TEXT_MUTED);
	_lcdGraphics.SetBackgroundColor(prevBg);

	LcdExplorerDelay(1000);

	// 2. Экран пошаговой инициализации периферии
	_lcdGraphics.ClearScreen();

	// Верхняя плашка заголовка
	_lcdGraphics.FillRectangle(0, 0, ST7789_WIDTH, 22, UI_COLOR_BG_PANEL);
	_lcdGraphics.DrawHorizontalLine(0, ST7789_WIDTH - 1, 22, UI_COLOR_BORDER);
	_lcdGraphics.SetBackgroundColor(UI_COLOR_BG_PANEL);
	_lcdGraphics.SetCursor(8, 3);
	_lcdGraphics.WriteString((char*)"SYSTEM BOOT", UI_COLOR_ACCENT_CYAN);
	_lcdGraphics.SetBackgroundColor(prevBg);

	// Внешняя скруглённая рамка прогресс-бара (x: 10..310, y: 60..70)
	uint16_t barW = INIT_LOAD_LINE_100_PERCENTS_ENDX - INIT_LOAD_LINE_STARTX;
	_lcdGraphics.FillRoundRect(INIT_LOAD_LINE_STARTX - 2, INIT_LOAD_LINE_Y - 2, 
		barW + 4, INIT_LOAD_LINE_WIDTH + 4, 5, UI_COLOR_BG_PANEL);
	_lcdGraphics.DrawRoundRect(INIT_LOAD_LINE_STARTX - 2, INIT_LOAD_LINE_Y - 2, 
		barW + 4, INIT_LOAD_LINE_WIDTH + 4, 5, UI_COLOR_BORDER);


	DrawLoading(INIT_LOAD_LINE_10_PERCENTS);
	LcdExplorerDelay(400);

	// Этап 1: USB CDC
	_lcdGraphics.ClearString(Sixth, 0);
	_lcdGraphics.SetTextPosition(Sixth, 2);
	_lcdGraphics.WriteString((char*)"[1/3] Init USB CDC...", UI_COLOR_TEXT_MAIN);
	LcdExplorerDelay(300);
	while (_cdcProtocolTransceiver.GetStateOfTheStateMachine() != CDCProtocolTransceiver::CDCFree) {
		if ((xTaskGetTickCount() - usbStartTick) >= usbTimeoutTicks) {
			break;
		}
		vTaskDelay(pdMS_TO_TICKS(5));
	}
	DrawLoading(INIT_LOAD_LINE_30_PERCENTS);
	_lcdGraphics.ClearString(Sixth, 0);
	_lcdGraphics.SetTextPosition(Sixth, 2);
	_lcdGraphics.WriteString((char*)"[1/3] USB CDC ready", UI_COLOR_ACCENT_GREEN);
	LcdExplorerDelay(400);

	// Этап 2: W25Q128 Flash (NoFsStorage)
	_lcdGraphics.ClearString(Seventh, 0);
	_lcdGraphics.SetTextPosition(Seventh, 2);
	_lcdGraphics.WriteString((char*)"[2/3] Mount W25Q128 Flash...", UI_COLOR_TEXT_MAIN);
	LcdExplorerDelay(500);

	while (!_noFsStorage.IsInit()) {
		vTaskDelay(pdMS_TO_TICKS(5));
	}
	DrawLoading(INIT_LOAD_LINE_70_PERCENTS);
	_lcdGraphics.ClearString(Seventh, 0);
	_lcdGraphics.SetTextPosition(Seventh, 2);
	_lcdGraphics.WriteString((char*)"[2/3] Flash storage ready", UI_COLOR_ACCENT_GREEN);
	LcdExplorerDelay(400);

	// Этап 3: CAN MCP2515
	_lcdGraphics.ClearString(Eighth, 0);
	_lcdGraphics.SetTextPosition(Eighth, 2);
	_lcdGraphics.WriteString((char*)"[3/3] Init CAN MCP2515...", UI_COLOR_TEXT_MAIN);
	LcdExplorerDelay(500);

	while (!_mcp2515Can.IsInitted()) {
		vTaskDelay(pdMS_TO_TICKS(5));
	}
	DrawLoading(INIT_LOAD_LINE_100_PERCENTS);
	_lcdGraphics.ClearString(Eighth, 0);
	_lcdGraphics.SetTextPosition(Eighth, 2);
	_lcdGraphics.WriteString((char*)"[3/3] CAN interface ready", UI_COLOR_ACCENT_GREEN);
	LcdExplorerDelay(400);

	// Финальный статус готовности
	_lcdGraphics.ClearString(Eleventh, 0);
	_lcdGraphics.SetTextPosition(Eleventh, 11);
	_lcdGraphics.WriteString((char*)"EMU SYSTEM READY", UI_COLOR_ACCENT_CYAN);
	LcdExplorerDelay(800);

	_lcdGraphics.ClearScreen();
	_lcdStateMachine->SetState(LcdOutState::FilesView);
	return;
}

void LcdExplorer::DrawScreenViewFiles() {
	DrawFileViewTable();
	_ButtonDrawerAnimator.DrawConnectionBadges(_activeConnections);

	_screenRowObjects.clear();
	uint8_t count = _noFsStorage.GetNumberOfUids();

	if (count == 0) {
		_lcdGraphics.SetTextPosition(Sixth, 12);
		_lcdGraphics.WriteString((char*)"No saved configs", UI_COLOR_TEXT_MUTED);
	} else {
		RenderVisibleSlotCards();
		_filesView.selectedLine = FILE_VIEW_DATA_FIRST_LINE;
	}

	// Нижняя панель кнопок (высота 40px)
	_lcdGraphics.FillRectangle(0, 200, ST7789_WIDTH, ST7789_HEIGHT - 200, UI_COLOR_BG_PANEL);
	_lcdGraphics.DrawHorizontalLine(0, ST7789_WIDTH - 1, 200, UI_COLOR_BORDER);

	_ButtonDrawerAnimator.DrawButton(_ButtonDrawerAnimator.GetLcdButtons().lcdViewButton, UI_COLOR_BG_PANEL);
	_ButtonDrawerAnimator.DrawButton(_ButtonDrawerAnimator.GetLcdButtons().lcdDeleteButton, UI_COLOR_BG_PANEL);
}

void LcdExplorer::DrawFileInfo(uint8_t number, std::string nameModel) {
	// Номер слота рисуем приглушённым серо-голубым цветом
	_lcdGraphics.SetTextPosition(_filesView.currentLine, _filesView.numberColumn);
	_lcdGraphics.WriteString((char*)std::to_string(number).c_str(), UI_COLOR_TEXT_MUTED);

	// Марку и модель рисуем ярким основным цветом текста
	_lcdGraphics.SetTextPosition(_filesView.currentLine, _filesView.fileNameColumn);
	_lcdGraphics.WriteString(nameModel.data(), UI_COLOR_TEXT_MAIN);

	_filesView.currentLine = (LCD_Line)((uint8_t)_filesView.currentLine + 1);
	return;
}

std::string LcdExplorer::GetCarNameAndModel(uint8_t uidIndex) {
	std::string carName = _noFsStorage.GetCarNames().at(uidIndex);

	// Сокращаем составные имена вроде "Chery_Omoda_Exeed" до "Chery", чтобы помещалось в 320px
	size_t underscorePos = carName.find('_');
	if (underscorePos != std::string::npos) {
		carName = carName.substr(0, underscorePos);
	}

	char buf[CAR_MODEL_NAME_SIZE + 1];
	memset(buf, 0, sizeof(buf));
	_noFsStorage.GetCarModelName(_noFsStorage.GetFileUids().at(uidIndex), buf);

	// Убираем хвостовые пробелы из 8-байтовой модели
	std::string modelStr(buf);
	while (!modelStr.empty() && modelStr.back() == ' ') {
		modelStr.pop_back();
	}

	std::string fullString = carName + "*" + modelStr;
	// Ограничиваем длину до 34 символов, чтобы строка не вылезала за рамку
	if (fullString.length() > 34) {
		fullString.resize(34);
	}
	return fullString;
}

void LcdExplorer::DrawFileViewTable() {
	// Шапка 28px в стиле ECU Emulator Studio
	_lcdGraphics.FillRectangle(0, 0, ST7789_WIDTH, 28, UI_COLOR_BG_PANEL);
	_lcdGraphics.DrawHorizontalLine(0, ST7789_WIDTH - 1, 28, UI_COLOR_BORDER);

	uint16_t prevBg = _lcdGraphics.GetBackgroundColor();
	_lcdGraphics.SetBackgroundColor(UI_COLOR_BG_PANEL);

	char headerBuf[32];
	snprintf(headerBuf, sizeof(headerBuf), "[OBD-II] SLOTS (%u/%u)",
			 _noFsStorage.GetNumberOfUids(), (uint8_t)MAX_FILES_NUMBER);
	_lcdGraphics.SetCursor(8, 6);
	_lcdGraphics.WriteString(headerBuf, UI_COLOR_ACCENT_CYAN);

	_lcdGraphics.SetBackgroundColor(prevBg);
}

void LcdExplorer::DrawScreenSlotDetails() {
    // 1. Шапка 28px с названием выбранного авто и бейджем [ACTIVE]
    _lcdGraphics.FillRectangle(0, 0, ST7789_WIDTH, 28, UI_COLOR_BG_PANEL);
    _lcdGraphics.DrawHorizontalLine(0, ST7789_WIDTH - 1, 28, UI_COLOR_BORDER);

    uint16_t prevBg = _lcdGraphics.GetBackgroundColor();
    _lcdGraphics.SetBackgroundColor(UI_COLOR_BG_PANEL);

    char titleBuf[32];
    std::string carTitle = GetCarNameAndModel(_selectedSlotIndex);
    if (carTitle.length() > 18) carTitle.resize(18);
    snprintf(titleBuf, sizeof(titleBuf), "[%02u] %s", _selectedSlotIndex + 1, carTitle.c_str());

    _lcdGraphics.SetCursor(8, 6);
    _lcdGraphics.WriteString(titleBuf, UI_COLOR_ACCENT_CYAN);

    uint8_t pidCount = _arbiter ? _arbiter->GetActiveEntriesCount() : 0;
    char countBuf[16];
    snprintf(countBuf, sizeof(countBuf), "%u PIDs", pidCount);
    _lcdGraphics.SetCursor(ST7789_WIDTH - 64, 6);
    _lcdGraphics.WriteString(countBuf, UI_COLOR_ACCENT_GREEN);

    _lcdGraphics.SetBackgroundColor(prevBg);

    // 2. Список карточек PID
    RenderVisiblePidCards();

    // 3. Подвал с кнопкой возврата
    _lcdGraphics.FillRectangle(0, 200, ST7789_WIDTH, ST7789_HEIGHT - 200, UI_COLOR_BG_PANEL);
    _lcdGraphics.DrawHorizontalLine(0, ST7789_WIDTH - 1, 200, UI_COLOR_BORDER);
    lcdButton backBtn = { 16, 303, 206, 233, UI_COLOR_ACCENT_CYAN, UI_COLOR_ACCENT_CYAN, (char*)"BACK TO SLOTS" };
    _ButtonDrawerAnimator.DrawButton(backBtn, UI_COLOR_BG_PANEL);
}

void LcdExplorer::RenderVisiblePidCards() {
    _lcdGraphics.FillRectangle(0, 30, ST7789_WIDTH, 169, UI_COLOR_BG_APP);

    uint8_t count = _arbiter ? _arbiter->GetActiveEntriesCount() : 0;
    if (count == 0) {
        _lcdGraphics.SetTextPosition(Sixth, 11);
        _lcdGraphics.WriteString((char*)"No PIDs in config", UI_COLOR_TEXT_MUTED);
        return;
    }

    if (_selectedPidIndex >= count) _selectedPidIndex = count - 1;
    if (_selectedPidIndex < _pidScrollOffset) {
        _pidScrollOffset = _selectedPidIndex;
    } else if (_selectedPidIndex >= _pidScrollOffset + 5) {
        _pidScrollOffset = _selectedPidIndex - 4;
    }

    uint8_t visibleCount = ((count - _pidScrollOffset) > 5) ? 5 : (count - _pidScrollOffset);
    for (uint8_t i = 0; i < visibleCount; i++) {
        uint8_t realIdx = _pidScrollOffset + i;
        const ArbiterPidEntry* entry = _arbiter->GetActiveEntryByIndex(realIdx);
        if (!entry) continue;

        const char* pidName = "Custom PID";
        char valBuf[20];
        FormatPidHumanReadable(entry->pid, entry->value, entry->dataLen, pidName, valBuf, sizeof(valBuf));

        _ButtonDrawerAnimator.DrawPidDetailCard(
            i,
            entry->pid,
            pidName,
            valBuf,
            (realIdx == _selectedPidIndex)
        );
    }
}

void LcdExplorer::FormatPidHumanReadable(uint8_t pid, uint32_t rawVal, uint8_t len, const char*& outName, char* outValBuf, size_t bufSize) {
    uint8_t  A = (len == 1) ? (rawVal & 0xFF) : ((rawVal >> 8) & 0xFF);
    uint8_t  B = (rawVal & 0xFF);
    uint16_t AB = static_cast<uint16_t>(rawVal & 0xFFFF);

    switch (pid) {
        case 0x03:
            outName = "Fuel System";
            snprintf(outValBuf, bufSize, "St:%u/%u", A, B);
            break;
        case 0x04:
            outName = "Engine Load";
            snprintf(outValBuf, bufSize, "%u %%", (A * 100) / 255);
            break;
        case 0x05:
            outName = "Coolant Temp";
            snprintf(outValBuf, bufSize, "%d C", static_cast<int>(A) - 40);
            break;
        case 0x06:
            outName = "STFT Bank 1";
            snprintf(outValBuf, bufSize, "%+d %%", ((static_cast<int>(A) - 128) * 100) / 128);
            break;
        case 0x07:
            outName = "LTFT Bank 1";
            snprintf(outValBuf, bufSize, "%+d %%", ((static_cast<int>(A) - 128) * 100) / 128);
            break;
        case 0x0A:
            outName = "Fuel Pressure";
            snprintf(outValBuf, bufSize, "%u kPa", A * 3);
            break;
        case 0x0B:
            outName = "Intake MAP";
            snprintf(outValBuf, bufSize, "%u kPa", A);
            break;
        case 0x0C:
            outName = "Engine RPM";
            snprintf(outValBuf, bufSize, "%u rpm", AB / 4);
            break;
        case 0x0D:
            outName = "Vehicle Speed";
            snprintf(outValBuf, bufSize, "%u km/h", A);
            break;
        case 0x0E:
            outName = "Timing Adv";
            snprintf(outValBuf, bufSize, "%+d deg", (static_cast<int>(A) / 2) - 64);
            break;
        case 0x0F:
            outName = "Intake Temp";
            snprintf(outValBuf, bufSize, "%d C", static_cast<int>(A) - 40);
            break;
        case 0x10:
            outName = "MAF Air Flow";
            snprintf(outValBuf, bufSize, "%u.%02u g/s", AB / 100, AB % 100);
            break;
        case 0x11:
            outName = "Throttle Pos";
            snprintf(outValBuf, bufSize, "%u %%", (A * 100) / 255);
            break;
        case 0x1C:
            outName = "OBD Standard";
            snprintf(outValBuf, bufSize, "Type %u", A);
            break;
        case 0x1E:
            outName = "Aux Input";
            snprintf(outValBuf, bufSize, "%s", (A & 0x01) ? "PTO ON" : "OFF");
            break;
        case 0x1F:
            outName = "Run Time";
            snprintf(outValBuf, bufSize, "%u s", AB);
            break;
        case 0x21:
            outName = "Dist w/ MIL";
            snprintf(outValBuf, bufSize, "%u km", AB);
            break;
        case 0x2F:
            outName = "Fuel Level";
            snprintf(outValBuf, bufSize, "%u %%", (A * 100) / 255);
            break;
        case 0x33:
            outName = "Baro Press";
            snprintf(outValBuf, bufSize, "%u kPa", A);
            break;
        case 0x42:
            outName = "ECU Voltage";
            snprintf(outValBuf, bufSize, "%u.%02u V", AB / 1000, (AB % 1000) / 10);
            break;
        case 0x46:
            outName = "Ambient Temp";
            snprintf(outValBuf, bufSize, "%d C", static_cast<int>(A) - 40);
            break;
        case 0x5C:
            outName = "Oil Temp";
            snprintf(outValBuf, bufSize, "%d C", static_cast<int>(A) - 40);
            break;
        default:
            outName = "OBD PID";
            snprintf(outValBuf, bufSize, "0x%lX", (unsigned long)rawVal);
            break;
    }
}

void LcdExplorer::DrawLoading(uint16_t percents) {
	DrawLoadingLine(INIT_LOAD_LINE_STARTX, percents, INIT_LOAD_LINE_Y);
	return;
}

void LcdExplorer::DrawLoadingLine(uint16_t startx, uint16_t endx, uint8_t starty) {
	uint16_t w = (endx > startx) ? (endx - startx) : 0;
	if (w > 0) {
		_lcdGraphics.FillRoundRect(startx, starty, w, INIT_LOAD_LINE_WIDTH, 4, UI_COLOR_ACCENT_CYAN);
	}
}

void LcdExplorer::WriteNewTextLine(uint8_t indentx, LCD_Line line, char* text) {
	_lcdGraphics.ClearString(line, 0);
  	_lcdGraphics.SetTextPosition(line, indentx);
  	_lcdGraphics.WriteString(text, _lcdGraphics.GetCurrentColor());
	return;
}

void LcdExplorer::OnModalNavToggle() {
	if (_storedLcdMachineState != LcdOutState::FileDeleteModalView) {
		return;
	}

	if (_modalFocus == ModalButtonFocus::Cancel) {
		_modalFocus = ModalButtonFocus::Confirm;
		_ButtonDrawerAnimator.ChooseButton(_ButtonDrawerAnimator._fileDeleteModal.buttonLeft);  // Confirm активна
		_ButtonDrawerAnimator.DrawButton(_ButtonDrawerAnimator._fileDeleteModal.buttonRight, UI_COLOR_BG_APP);
	} else {
		_modalFocus = ModalButtonFocus::Cancel;
		_ButtonDrawerAnimator.DrawButton(_ButtonDrawerAnimator._fileDeleteModal.buttonLeft, UI_COLOR_BG_APP);
		_ButtonDrawerAnimator.ChooseButton(_ButtonDrawerAnimator._fileDeleteModal.buttonRight); // Cancel активна
	}
}

void LcdExplorer::OnModalConfirmPress() {
	if (_storedLcdMachineState != LcdOutState::FileDeleteModalView) {
		return;
	}

	if (_modalFocus == ModalButtonFocus::Confirm) {
		_ButtonDrawerAnimator.AnimateButton(_ButtonDrawerAnimator._fileDeleteModal.buttonLeft);

		// Находим UID выбранной строки из _screenRowObjects и удаляем конфигурацию
		auto it = _screenRowObjects.find(_filesView.selectedLine); // или текущая выбранная строка
		if (it != _screenRowObjects.end()) {
			_noFsStorage.DeleteRecord(it->second);
		}
	} else {
		_ButtonDrawerAnimator.AnimateButton(_ButtonDrawerAnimator._fileDeleteModal.buttonRight);
	}

	_lcdStateMachine->SetState(LcdOutState::FilesView);
	_needRedraw = true;
}

void LcdExplorer::SetConnectionFlag(ConnectionFlags flag, bool connected) {
	uint8_t newMask = connected
		? (_activeConnections | static_cast<uint8_t>(flag))
		: (_activeConnections & ~static_cast<uint8_t>(flag));

	if (_activeConnections != newMask) {
		_activeConnections = newMask;
		_needStatusRedraw = true;
	}
}

void LcdExplorer::OnUsbConnectionChanged(bool isConnected) {
	SetConnectionFlag(CONN_USB, isConnected);
}

