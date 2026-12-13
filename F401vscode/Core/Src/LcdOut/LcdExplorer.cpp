
#include "LcdExplorer.hpp"
#include "CDCProtocolTransceiver.hpp"
#include "LcdKeyController.hpp"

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
    // Живое обновление динамических PID без мерцания рамок (раз в 200 мс)
    static uint32_t lastDynUiTick = 0;
    if (_storedLcdMachineState == LcdOutState::SlotDetailsView &&
        _arbiter && _arbiter->HasDynamicPids() && _arbiter->IsDynamicEnabled()) {
        uint32_t now = HAL_GetTick();
        if (now - lastDynUiTick >= 200) {
            lastDynUiTick = now;
            UpdateVisibleDynamicPidValues();
        }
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
    	case LcdOutState::PidEditModalView: 
    		DrawScreenPidEditModal(); 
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
                    _isConfigDirty = false;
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
            } else if (key == Button::Enter && pidCount > 0) {
                // Инициализируем буфер ввода текущим физическим значением PID
                const ArbiterPidEntry* entry = _arbiter->GetActiveEntryByIndex(_selectedPidIndex);
                if (entry) {
                    const char* name = "";
                    const char* unit = "";
                    int32_t curPhys = 0, minVal = 0, maxVal = 0;
                    bool allowNeg = false;
                    GetPidEditMeta(entry->pid, entry->value, entry->dataLen, name, unit, curPhys, minVal, maxVal, allowNeg);

                    if (curPhys < 0) {
                        _pidEditNegative = true;
                        curPhys = -curPhys;
                    } else {
                        _pidEditNegative = false;
                    }
                    snprintf(_pidEditBuffer, sizeof(_pidEditBuffer), "%ld", (long)curPhys);
                    _pidEditLen = static_cast<uint8_t>(strlen(_pidEditBuffer));

                    if (_keyController) _keyController->SetNumericMode(true);
                    _lcdStateMachine->SetState(LcdOutState::PidEditModalView);
                }
            } else if (key == Button::Bbutton && _arbiter) {
                // Сохранение изменённой конфигурации из RAM во Flash W25Q128
                lcdButton saveBtn = { 167, 307, 206, 233, UI_COLOR_ACCENT_GREEN, UI_COLOR_ACCENT_GREEN, (char*)"SAVE FLASH [B]" };
                _ButtonDrawerAnimator.AnimateButton(saveBtn);

                if (_arbiter->SaveConfigToStorage(_noFsStorage)) {
                    _isConfigDirty = false;
                    DrawScreenSlotDetails(); // Перерисовываем подвал (кнопка SAVE FLASH вернётся в спокойный цвет)
                }
            } else if (key == Button::Cbutton && _arbiter && _arbiter->HasDynamicPids()) {
                _arbiter->SetDynamicEnabled(!_arbiter->IsDynamicEnabled());
                DrawScreenSlotDetails(); // Обновляем бейдж [C] RUN <-> [C] PAUSE в шапке
            } else if (key == Button::Escape) {
                lcdButton backBtn = { 12, 152, 206, 233, UI_COLOR_ACCENT_CYAN, UI_COLOR_ACCENT_CYAN, (char*)"BACK [#]" };
                _ButtonDrawerAnimator.AnimateButton(backBtn);
                _lcdStateMachine->SetState(LcdOutState::FilesView);
            }
        } break;

        case LcdOutState::PidEditModalView: {
            if (!_arbiter) break;
            const ArbiterPidEntry* entry = _arbiter->GetActiveEntryByIndex(_selectedPidIndex);
            if (!entry) break;

            const char* name = "";
            const char* unit = "";
            int32_t curPhys = 0, minVal = 0, maxVal = 0;
            bool allowNeg = false;
            GetPidEditMeta(entry->pid, entry->value, entry->dataLen, name, unit, curPhys, minVal, maxVal, allowNeg);

            // Ввод цифр 0..9
            char digitChar = 0;
            switch (key) {
                case Button::Zero:  digitChar = '0'; break;
                case Button::One:   digitChar = '1'; break;
                case Button::Two:   digitChar = '2'; break;
                case Button::Three: digitChar = '3'; break;
                case Button::Four:  digitChar = '4'; break;
                case Button::Five:  digitChar = '5'; break;
                case Button::Six:   digitChar = '6'; break;
                case Button::Seven: digitChar = '7'; break;
                case Button::Eight: digitChar = '8'; break;
                case Button::Nine:  digitChar = '9'; break;
                default: break;
            }

            if (digitChar != 0) {
                if (_pidEditLen == 1 && _pidEditBuffer[0] == '0') {
                    // Заменяем ведущий ноль на новую цифру
                    _pidEditBuffer[0] = digitChar;
                } else if (_pidEditLen < 5) {
                    _pidEditBuffer[_pidEditLen++] = digitChar;
                    _pidEditBuffer[_pidEditLen] = '\0';
                }
                DrawScreenPidEditModal();
            } else if (key == Button::Dbutton) {
                // Backspace (стереть последний символ)
                if (_pidEditLen > 1) {
                    _pidEditBuffer[--_pidEditLen] = '\0';
                } else {
                    _pidEditBuffer[0] = '0';
                    _pidEditBuffer[1] = '\0';
                    _pidEditLen = 1;
                    _pidEditNegative = false;
                }
                DrawScreenPidEditModal();
            } else if (key == Button::AsteriskButton && allowNeg) {
                // Смена знака +/-
                _pidEditNegative = !_pidEditNegative;
                DrawScreenPidEditModal();
            } else if (key == Button::Abutton) {
                // Применить новое значение в RAM на лету
                int32_t enteredVal = static_cast<int32_t>(strtol(_pidEditBuffer, nullptr, 10));
                if (_pidEditNegative) enteredVal = -enteredVal;

                if (enteredVal < minVal) enteredVal = minVal;
                if (enteredVal > maxVal) enteredVal = maxVal;

                uint32_t newRaw = ConvertPhysicalToRaw(entry->pid, enteredVal, entry->dataLen);
                _arbiter->UpdateActivePidRawValue(_selectedPidIndex, newRaw);
                _isConfigDirty = true;

                if (_keyController) _keyController->SetNumericMode(false);
                _lcdStateMachine->SetState(LcdOutState::SlotDetailsView);
            } else if (key == Button::SharpButton) {
                // Отмена без сохранения
                if (_keyController) _keyController->SetNumericMode(false);
                _lcdStateMachine->SetState(LcdOutState::SlotDetailsView);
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
    // 1. Шапка 28px с названием выбранного авто и статусом справа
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

    if (_arbiter && _arbiter->HasDynamicPids()) {
        bool isRun = _arbiter->IsDynamicEnabled();
        const char* dynLabel = isRun ? "[C] RUN" : "[C] PAUSE";
        uint16_t dynColor = isRun ? UI_COLOR_ACCENT_GREEN : UI_COLOR_ACCENT_CYAN;

        _lcdGraphics.SetCursor(ST7789_WIDTH - 82, 6);
        _lcdGraphics.WriteString((char*)dynLabel, dynColor);
    } else {
        uint8_t pidCount = _arbiter ? _arbiter->GetActiveEntriesCount() : 0;
        char countBuf[16];
        snprintf(countBuf, sizeof(countBuf), "%u PIDs", pidCount);
        _lcdGraphics.SetCursor(ST7789_WIDTH - 64, 6);
        _lcdGraphics.WriteString(countBuf, UI_COLOR_ACCENT_GREEN);
    }

    _lcdGraphics.SetBackgroundColor(prevBg);

    // 2. Список карточек PID
    RenderVisiblePidCards();

    // 3. Подвал с двумя кнопками: BACK [#] слева и SAVE FLASH [B] справа
    _lcdGraphics.FillRectangle(0, 200, ST7789_WIDTH, ST7789_HEIGHT - 200, UI_COLOR_BG_PANEL);
    _lcdGraphics.DrawHorizontalLine(0, ST7789_WIDTH - 1, 200, UI_COLOR_BORDER);

    lcdButton backBtn = {
        12, 152, 206, 233,
        UI_COLOR_ACCENT_CYAN,
        UI_COLOR_ACCENT_CYAN,
        (char*)"BACK [#]"
    };

    uint16_t saveColor = _isConfigDirty ? UI_COLOR_ACCENT_GREEN : UI_COLOR_TEXT_MUTED;
    lcdButton saveBtn = {
        167, 307, 206, 233,
        saveColor,
        UI_COLOR_ACCENT_GREEN,
        (char*)"SAVE FLASH [B]"
    };

    _ButtonDrawerAnimator.DrawButton(backBtn, UI_COLOR_BG_PANEL);
    _ButtonDrawerAnimator.DrawButton(saveBtn, UI_COLOR_BG_PANEL);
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

void LcdExplorer::DrawScreenPidEditModal() {
    if (!_arbiter) return;
    const ArbiterPidEntry* entry = _arbiter->GetActiveEntryByIndex(_selectedPidIndex);
    if (!entry) return;

    const char* pidName = "";
    const char* unitStr = "";
    int32_t curPhys = 0, minVal = 0, maxVal = 0;
    bool allowNeg = false;

    GetPidEditMeta(entry->pid, entry->value, entry->dataLen, pidName, unitStr, curPhys, minVal, maxVal, allowNeg);

    char rangeHint[40];
    snprintf(rangeHint, sizeof(rangeHint), "Range: %ld..%ld %s", (long)minVal, (long)maxVal, unitStr);

    char displayBuf[16];
    if (_pidEditNegative) {
        snprintf(displayBuf, sizeof(displayBuf), "-%s", (_pidEditLen > 0) ? _pidEditBuffer : "0");
    } else {
        snprintf(displayBuf, sizeof(displayBuf), "%s", (_pidEditLen > 0) ? _pidEditBuffer : "0");
    }

    // Вычисляем предварительный сырой код SAE J1979 прямо во время набора цифр с клавиатуры
    int32_t typedVal = static_cast<int32_t>(strtol(_pidEditBuffer, nullptr, 10));
    if (_pidEditNegative) typedVal = -typedVal;
    if (typedVal < minVal) typedVal = minVal;
    if (typedVal > maxVal) typedVal = maxVal;
    uint32_t previewRaw = ConvertPhysicalToRaw(entry->pid, typedVal, entry->dataLen);
    char rawPreview[32];
    if (entry->dataLen == 1) {
        snprintf(rawPreview, sizeof(rawPreview), "Raw: %lu [0x%02lX]", (unsigned long)previewRaw, (unsigned long)(previewRaw & 0xFF));
    } else {
        snprintf(rawPreview, sizeof(rawPreview), "Raw: %lu [0x%04lX]", (unsigned long)previewRaw, (unsigned long)(previewRaw & 0xFFFF));
    }
    _ButtonDrawerAnimator.DrawPidEditModal(entry->pid, pidName, rangeHint, displayBuf, unitStr, rawPreview);
}

void LcdExplorer::UpdateVisibleDynamicPidValues() {
    if (!_arbiter) return;
    uint8_t count = _arbiter->GetActiveEntriesCount();
    if (count == 0) return;

    uint8_t visibleCount = ((count - _pidScrollOffset) > 5) ? 5 : (count - _pidScrollOffset);
    for (uint8_t i = 0; i < visibleCount; i++) {
        uint8_t realIdx = _pidScrollOffset + i;
        const ArbiterPidEntry* entry = _arbiter->GetActiveEntryByIndex(realIdx);
        if (!entry || entry->dynMode == PidDynamicMode::Static) {
            continue; // Статические карточки вообще не трогаем
        }

        const char* pidName = "";
        char valBuf[20];
        FormatPidHumanReadable(entry->pid, entry->value, entry->dataLen, pidName, valBuf, sizeof(valBuf));

        _ButtonDrawerAnimator.UpdatePidCardValueOnly(
            i,
            valBuf,
            (realIdx == _selectedPidIndex)
        );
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

void LcdExplorer::GetPidEditMeta(uint8_t pid, uint32_t rawVal, uint8_t len, const char*& outName, const char*& outUnit,
                                 int32_t& outCurPhys, int32_t& outMin, int32_t& outMax, bool& outAllowNegative) {
    uint8_t  A  = (len == 1) ? (rawVal & 0xFF) : ((rawVal >> 8) & 0xFF);
    uint16_t AB = static_cast<uint16_t>(rawVal & 0xFFFF);

    outAllowNegative = false;
    switch (pid) {
        case 0x04: outName = "Engine Load";   outUnit = "%";      outCurPhys = (A * 100) / 255; outMin = 0;   outMax = 100;   break;
        case 0x05: outName = "Coolant Temp";  outUnit = "C";      outCurPhys = (int32_t)A - 40; outMin = -40; outMax = 215;   outAllowNegative = true; break;
        case 0x06: outName = "STFT Bank 1";   outUnit = "%";      outCurPhys = (((int32_t)A - 128) * 100) / 128; outMin = -100; outMax = 99; outAllowNegative = true; break;
        case 0x07: outName = "LTFT Bank 1";   outUnit = "%";      outCurPhys = (((int32_t)A - 128) * 100) / 128; outMin = -100; outMax = 99; outAllowNegative = true; break;
        case 0x08: outName = "STFT Bank 2";   outUnit = "%";      outCurPhys = (((int32_t)A - 128) * 100) / 128; outMin = -100; outMax = 99; outAllowNegative = true; break;
        case 0x09: outName = "LTFT Bank 2";   outUnit = "%";      outCurPhys = (((int32_t)A - 128) * 100) / 128; outMin = -100; outMax = 99; outAllowNegative = true; break;
        case 0x0A: outName = "Fuel Pressure"; outUnit = "kPa";    outCurPhys = A * 3;           outMin = 0;   outMax = 765;   break;
        case 0x0B: outName = "Intake MAP";    outUnit = "kPa";    outCurPhys = A;               outMin = 0;   outMax = 255;   break;
        case 0x0C: outName = "Engine RPM";    outUnit = "rpm";    outCurPhys = AB / 4;          outMin = 0;   outMax = 16383; break;
        case 0x0D: outName = "Vehicle Speed"; outUnit = "km/h";   outCurPhys = A;               outMin = 0;   outMax = 255;   break;
        case 0x0E: outName = "Timing Adv";    outUnit = "deg";    outCurPhys = ((int32_t)A / 2) - 64; outMin = -64; outMax = 63; outAllowNegative = true; break;
        case 0x0F: outName = "Intake Temp";   outUnit = "C";      outCurPhys = (int32_t)A - 40; outMin = -40; outMax = 215;   outAllowNegative = true; break;
        case 0x10: outName = "MAF Air Flow";  outUnit = "x0.1g/s";outCurPhys = AB / 10;         outMin = 0;   outMax = 6553;  break;
        case 0x11: outName = "Throttle Pos";  outUnit = "%";      outCurPhys = (A * 100) / 255; outMin = 0;   outMax = 100;   break;
        case 0x1C: outName = "OBD Standard";  outUnit = "code";   outCurPhys = A;               outMin = 0;   outMax = 255;   break;
        case 0x1E: outName = "Aux PTO (0/1)"; outUnit = "flag";   outCurPhys = A & 0x01;        outMin = 0;   outMax = 1;     break;
        case 0x1F: outName = "Run Time";      outUnit = "s";      outCurPhys = (len == 1) ? A : AB; outMin = 0; outMax = (len == 1) ? 255 : 65535; break;
        case 0x21: outName = "Dist w/ MIL";   outUnit = "km";     outCurPhys = AB;              outMin = 0;   outMax = 65535; break;
        case 0x22: outName = "Rail Press Rel";outUnit = "kPa";    outCurPhys = (AB * 79) / 1000;outMin = 0;   outMax = 5177;  break;
        case 0x23: outName = "Rail Press GDI";outUnit = "kPa";    outCurPhys = AB * 10;         outMin = 0;   outMax = 655350;break;
        case 0x2C: outName = "Commanded EGR"; outUnit = "%";      outCurPhys = (A * 100) / 255; outMin = 0;   outMax = 100;   break;
        case 0x2D: outName = "EGR Error";     outUnit = "%";      outCurPhys = (((int32_t)A - 128) * 100) / 128; outMin = -100; outMax = 99; outAllowNegative = true; break;
        case 0x2E: outName = "Evap Purge";    outUnit = "%";      outCurPhys = (A * 100) / 255; outMin = 0;   outMax = 100;   break;
        case 0x2F: outName = "Fuel Level";    outUnit = "%";      outCurPhys = (A * 100) / 255; outMin = 0;   outMax = 100;   break;
        case 0x30: outName = "Warm-ups";      outUnit = "cnt";    outCurPhys = A;               outMin = 0;   outMax = 255;   break;
        case 0x31: outName = "Dist Clr DTC";  outUnit = "km";     outCurPhys = AB;              outMin = 0;   outMax = 65535; break;
        case 0x33: outName = "Baro Press";    outUnit = "kPa";    outCurPhys = A;               outMin = 0;   outMax = 255;   break;
        case 0x3C: outName = "Catalyst Temp"; outUnit = "C";      outCurPhys = ((int32_t)AB / 10) - 40; outMin = -40; outMax = 6513; outAllowNegative = true; break;
        case 0x42: outName = "ECU Voltage";   outUnit = "x0.1V";  outCurPhys = AB / 100;        outMin = 0;   outMax = 655;   break;
        case 0x43: outName = "Abs Load";      outUnit = "%";      outCurPhys = (AB * 100) / 255;outMin = 0;   outMax = 25700; break;
        case 0x45: outName = "Rel Throttle";  outUnit = "%";      outCurPhys = (A * 100) / 255; outMin = 0;   outMax = 100;   break;
        case 0x46: outName = "Ambient Temp";  outUnit = "C";      outCurPhys = (int32_t)A - 40; outMin = -40; outMax = 215;   outAllowNegative = true; break;
        case 0x47: outName = "Abs Throttle B";outUnit = "%";      outCurPhys = (A * 100) / 255; outMin = 0;   outMax = 100;   break;
        case 0x49: outName = "Pedal Pos D";   outUnit = "%";      outCurPhys = (A * 100) / 255; outMin = 0;   outMax = 100;   break;
        case 0x4A: outName = "Pedal Pos E";   outUnit = "%";      outCurPhys = (A * 100) / 255; outMin = 0;   outMax = 100;   break;
        case 0x4C: outName = "Throttle Act";  outUnit = "%";      outCurPhys = (A * 100) / 255; outMin = 0;   outMax = 100;   break;
        case 0x4D: outName = "Time w/ MIL";   outUnit = "min";    outCurPhys = AB;              outMin = 0;   outMax = 65535; break;
        case 0x4E: outName = "Time Clr DTC";  outUnit = "min";    outCurPhys = AB;              outMin = 0;   outMax = 65535; break;
        case 0x51: outName = "Fuel Type";     outUnit = "code";   outCurPhys = A;               outMin = 0;   outMax = 23;    break;
        case 0x52: outName = "Ethanol Fuel";  outUnit = "%";      outCurPhys = (A * 100) / 255; outMin = 0;   outMax = 100;   break;
        case 0x59: outName = "Rail Press Abs";outUnit = "kPa";    outCurPhys = AB * 10;         outMin = 0;   outMax = 655350;break;
        case 0x5A: outName = "Rel Pedal Pos"; outUnit = "%";      outCurPhys = (A * 100) / 255; outMin = 0;   outMax = 100;   break;
        case 0x5C: outName = "Oil Temp";      outUnit = "C";      outCurPhys = (int32_t)A - 40; outMin = -40; outMax = 215;   outAllowNegative = true; break;
        case 0x5E: outName = "Fuel Rate";     outUnit = "L/h";    outCurPhys = AB / 20;         outMin = 0;   outMax = 3276;  break;
        case 0x61: outName = "Demand Torque"; outUnit = "%";      outCurPhys = (int32_t)A - 125;outMin = -125;outMax = 130;   outAllowNegative = true; break;
        case 0x62: outName = "Actual Torque"; outUnit = "%";      outCurPhys = (int32_t)A - 125;outMin = -125;outMax = 130;   outAllowNegative = true; break;
        case 0x63: outName = "Ref Torque";    outUnit = "Nm";     outCurPhys = AB;              outMin = 0;   outMax = 65535; break;
        default:   outName = "PID Value";     outUnit = "raw";    outCurPhys = (int32_t)rawVal; outMin = 0;   outMax = (len == 1) ? 255 : 65535; break;
    }
}

uint32_t LcdExplorer::ConvertPhysicalToRaw(uint8_t pid, int32_t physVal, uint8_t len) {
    (void)len;
    switch (pid) {
        case 0x04: case 0x11: case 0x2C: case 0x2E: case 0x2F:
        case 0x43: case 0x45: case 0x47: case 0x49: case 0x4A:
        case 0x4C: case 0x52: case 0x5A:
            return static_cast<uint32_t>((physVal * 255 + 50) / 100);
        case 0x05: case 0x0F: case 0x46: case 0x5C:
            return static_cast<uint32_t>(physVal + 40);
        case 0x06: case 0x07: case 0x08: case 0x09: case 0x2D:
            return static_cast<uint32_t>(((physVal * 128) / 100) + 128);
        case 0x0A:
            return static_cast<uint32_t>(physVal / 3);
        case 0x0C:
            return static_cast<uint32_t>(physVal * 4);
        case 0x0E:
            return static_cast<uint32_t>((physVal + 64) * 2);
        case 0x10:
            return static_cast<uint32_t>(physVal * 10);  // x0.1 g/s -> raw (100 * g/s)
        case 0x22:
            return static_cast<uint32_t>((physVal * 1000) / 79);
        case 0x23: case 0x59:
            return static_cast<uint32_t>(physVal / 10);
        case 0x3C:
            return static_cast<uint32_t>((physVal + 40) * 10);
        case 0x42:
            return static_cast<uint32_t>(physVal * 100); // x0.1 V -> raw mV
        case 0x5E:
            return static_cast<uint32_t>(physVal * 20);
        case 0x61: case 0x62:
            return static_cast<uint32_t>(physVal + 125);
        default:
            return static_cast<uint32_t>(physVal);
    }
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

