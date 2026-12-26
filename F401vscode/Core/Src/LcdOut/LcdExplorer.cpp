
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
        case LcdOutState::DtcListView:
            DrawScreenDtcList();
        break;
        case LcdOutState::DtcAddModalView:
            DrawScreenDtcAddModal();
        break;
        case LcdOutState::VehicleInfoView:
            DrawScreenVehicleInfo();
        break;
        case LcdOutState::FreezeFrameView:
            DrawScreenFreezeFrame();
        break;
        case LcdOutState::DiagMonitorsView:
            DrawScreenDiagMonitors();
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
            } else if (key == Button::Abutton && _arbiter) {
                _lcdStateMachine->SetState(LcdOutState::VehicleInfoView);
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
            } else if (key == Button::Dbutton && _arbiter) {
                _selectedDtcIndex = 0;
                _dtcScrollOffset = 0;
                _lcdStateMachine->SetState(LcdOutState::DtcListView);
            } else if (key == Button::Zero && _arbiter) {
                _selectedFfIndex = 0;
                _ffScrollOffset = 0;
                _ffReturnState = LcdOutState::SlotDetailsView;
                _lcdStateMachine->SetState(LcdOutState::FreezeFrameView);
            } else if (key == Button::Escape) {
                lcdButton backBtn = { 12, 152, 206, 233, UI_COLOR_ACCENT_CYAN, UI_COLOR_ACCENT_CYAN, (char*)"BACK [#]" };
                _ButtonDrawerAnimator.AnimateButton(backBtn);
                _lcdStateMachine->SetState(LcdOutState::FilesView);
            } else if (key == Button::AsteriskButton && _arbiter) {
             _monServiceTab = 0;
             _selectedMonIndex = 0;
             _monScrollOffset = 0;
             _lcdStateMachine->SetState(LcdOutState::DiagMonitorsView);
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
        case LcdOutState::DtcListView: {
            uint8_t dtcCount = 0;
            if (_arbiter) {
                if (_dtcServiceTab == 0)      dtcCount = _arbiter->GetDtcCount();
                else if (_dtcServiceTab == 1) dtcCount = _arbiter->GetPendingDtcCount();
                else                          dtcCount = _arbiter->GetPermanentDtcCount();
            }

            if (key == Button::ArrowUp && dtcCount > 0) {
                _selectedDtcIndex = (_selectedDtcIndex > 0) ? (_selectedDtcIndex - 1) : (dtcCount - 1);
                RenderVisibleDtcCards();
            } else if (key == Button::ArrowDown && dtcCount > 0) {
                _selectedDtcIndex = (_selectedDtcIndex + 1 < dtcCount) ? (_selectedDtcIndex + 1) : 0;
                RenderVisibleDtcCards();
            } else if (key == Button::Bbutton && _arbiter) {
                // Переключение вкладки: Service 03 (Confirmed) -> Service 07 (Pending) -> Service 0A (Permanent)
                _dtcServiceTab = (_dtcServiceTab + 1) % 3;
                _selectedDtcIndex = 0;
                _dtcScrollOffset = 0;
                DrawScreenDtcList();
            } else if (key == Button::Abutton && _arbiter && dtcCount < OBD_ARBITER_MAX_DTCS) {
                _dtcSysIndex = 0;
                memset(_dtcDigits, 0, sizeof(_dtcDigits));
                _dtcDigitsLen = 0;
                if (_keyController) _keyController->SetNumericMode(true);
                _lcdStateMachine->SetState(LcdOutState::DtcAddModalView);
            } else if (key == Button::Dbutton && _arbiter && dtcCount > 0) {
                bool removed = false;
                if (_dtcServiceTab == 0)      removed = _arbiter->RemoveDtcByIndex(_selectedDtcIndex);
                else if (_dtcServiceTab == 1) removed = _arbiter->RemovePendingDtcByIndex(_selectedDtcIndex);
                else                          removed = _arbiter->RemovePermanentDtcByIndex(_selectedDtcIndex);

                if (removed) {
                    _isConfigDirty = true;
                    DrawScreenDtcList();
                }
            } else if (key == Button::Cbutton && _arbiter && dtcCount > 0) {
                if (_dtcServiceTab == 0)      _arbiter->ClearAllDtcs();
                else if (_dtcServiceTab == 1) _arbiter->ClearPendingDtcs();
                else                          _arbiter->ClearPermanentDtcs();

                _selectedDtcIndex = 0;
                _dtcScrollOffset = 0;
                _isConfigDirty = true;
                DrawScreenDtcList();
            } else if (key == Button::Escape) {
                lcdButton backBtn = { 8, 102, 206, 233, UI_COLOR_ACCENT_CYAN, UI_COLOR_ACCENT_CYAN, (char*)"BACK [#]" };
                _ButtonDrawerAnimator.AnimateButton(backBtn);
                _lcdStateMachine->SetState(LcdOutState::SlotDetailsView);
            } else if (key == Button::Enter && _arbiter && dtcCount > 0) {
                _selectedFfIndex = 0;
                _ffScrollOffset = 0;
                _ffReturnState = LcdOutState::DtcListView;
                _lcdStateMachine->SetState(LcdOutState::FreezeFrameView);
            }
        } break;
        case LcdOutState::VehicleInfoView: {
            if (key == Button::Escape) {
                lcdButton backBtn = { 12, 152, 206, 233, UI_COLOR_ACCENT_CYAN, UI_COLOR_ACCENT_CYAN, (char*)"BACK [#]" };
                _ButtonDrawerAnimator.AnimateButton(backBtn);
                _lcdStateMachine->SetState(LcdOutState::SlotDetailsView);
            }
        } 
        break;
        case LcdOutState::DtcAddModalView:
            if (key == Button::AsteriskButton) {
                // Циклическое переключение буквы системы P -> C -> B -> U
                _dtcSysIndex = (_dtcSysIndex + 1) % 4;
                DrawScreenDtcAddModal();
            } else if (key == Button::SharpButton) {
                // Отмена
                if (_keyController) _keyController->SetNumericMode(false);
                _lcdStateMachine->SetState(LcdOutState::DtcListView);
            } else if (key == Button::Five && _dtcDigitsLen == 4) {
                uint16_t newCode = EncodeDtcInput();
                if (_arbiter) {
                    bool added = false;
                    if (_dtcServiceTab == 0)      added = _arbiter->AddDtc(newCode);
                    else if (_dtcServiceTab == 1) added = _arbiter->AddPendingDtc(newCode);
                    else                          added = _arbiter->AddPermanentDtc(newCode);
                    if (added) _isConfigDirty = true;
                }
                if (_keyController) _keyController->SetNumericMode(false);
                _lcdStateMachine->SetState(LcdOutState::DtcListView);
            } else {
                // Ввод 4 символов кода: первый символ 0..3, остальные 0..9 и A..D (повторное нажатие D листает D -> E -> F)
                char ch = 0;
                switch (key) {
                    case Button::Zero:  ch = '0'; break;
                    case Button::One:   ch = '1'; break;
                    case Button::Two:   ch = '2'; break;
                    case Button::Three: ch = '3'; break;
                    case Button::Four:  ch = '4'; break;
                    case Button::Five:  ch = '5'; break;
                    case Button::Six:   ch = '6'; break;
                    case Button::Seven: ch = '7'; break;
                    case Button::Eight: ch = '8'; break;
                    case Button::Nine:  ch = '9'; break;
                    case Button::Abutton: ch = 'A'; break;
                    case Button::Bbutton: ch = 'B'; break;
                    case Button::Cbutton: ch = 'C'; break;
                    case Button::Dbutton: ch = 'D'; break;
                    default: break;
                }

                if (ch != 0) {
                    if (_dtcDigitsLen == 0) {
                        // Первый разряд после буквы P/C/B/U по стандарту SAE J2012 может быть только 0, 1, 2 или 3
                        if (ch >= '0' && ch <= '3') {
                            _dtcDigits[_dtcDigitsLen++] = ch;
                            DrawScreenDtcAddModal();
                        }
                    } else if (_dtcDigitsLen < 4) {
                        _dtcDigits[_dtcDigitsLen++] = ch;
                        DrawScreenDtcAddModal();
                    } else if (ch == 'D') {
                        // Если 4 символа уже введены — клавиша D позволяет пролистать последний символ D -> E -> F -> 0
                        char last = _dtcDigits[3];
                        if (last == 'D') _dtcDigits[3] = 'E';
                        else if (last == 'E') _dtcDigits[3] = 'F';
                        else _dtcDigits[3] = 'D';
                        DrawScreenDtcAddModal();
                    }
                }
            }
        break;
        case LcdOutState::FreezeFrameView: {
            uint8_t ffCount = (_arbiter && _arbiter->HasFreezeFrameData()) ? _arbiter->GetFreezeFrameData().entriesCount : 0;

            if (key == Button::ArrowUp && ffCount > 0) {
                _selectedFfIndex = (_selectedFfIndex > 0) ? (_selectedFfIndex - 1) : (ffCount - 1);
                RenderVisibleFreezeFrameCards();
            } else if (key == Button::ArrowDown && ffCount > 0) {
                _selectedFfIndex = (_selectedFfIndex + 1 < ffCount) ? (_selectedFfIndex + 1) : 0;
                RenderVisibleFreezeFrameCards();
            } else if (key == Button::Escape || key == Button::Enter) {
                lcdButton backBtn = { 16, 303, 206, 233, UI_COLOR_ACCENT_CYAN, UI_COLOR_ACCENT_CYAN, (char*)"BACK TO PIDs [#]" };
                _ButtonDrawerAnimator.AnimateButton(backBtn);
                _lcdStateMachine->SetState(_ffReturnState);
            }
        } break;
        case LcdOutState::DiagMonitorsView: {
            uint8_t totalItems = 0;
            if (_arbiter) {
                totalItems = (_monServiceTab == 0) ? _arbiter->GetService05Count() : _arbiter->GetService06Count();
            }

            if (key == Button::ArrowUp && totalItems > 0) {
                _selectedMonIndex = (_selectedMonIndex > 0) ? (_selectedMonIndex - 1) : (totalItems - 1);
                RenderVisibleMonitorCards();
            } else if (key == Button::ArrowDown && totalItems > 0) {
                _selectedMonIndex = (_selectedMonIndex + 1 < totalItems) ? (_selectedMonIndex + 1) : 0;
                RenderVisibleMonitorCards();
            } else if (key == Button::Bbutton && _arbiter) {
                // Переключение между Service 05 (O2 Sensors) и Service 06 (On-Board Monitors)
                _monServiceTab = (_monServiceTab == 0) ? 1 : 0;
                _selectedMonIndex = 0;
                _monScrollOffset = 0;
                DrawScreenDiagMonitors();
            } else if (key == Button::Escape) {
                lcdButton backBtn = { 12, 152, 206, 233, UI_COLOR_ACCENT_CYAN, UI_COLOR_ACCENT_CYAN, (char*)"BACK [#]" };
                _ButtonDrawerAnimator.AnimateButton(backBtn);
                _lcdStateMachine->SetState(LcdOutState::SlotDetailsView);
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

void LcdExplorer::FormatDtcCode(uint16_t word, char* outCodeBuf, const char*& outDesc) {
    static const char kSysChars[4] = { 'P', 'C', 'B', 'U' };
    uint8_t sysIdx = (word >> 14) & 0x03;
    uint8_t d1     = (word >> 12) & 0x03;
    uint16_t rest  = word & 0x0FFF;

    snprintf(outCodeBuf, 8, "%c%u%03X", kSysChars[sysIdx], d1, rest);

    switch (word) {
        case 0x0300: outDesc = "Random Misfire";    break;
        case 0x0301: outDesc = "Cyl 1 Misfire";     break;
        case 0x0302: outDesc = "Cyl 2 Misfire";     break;
        case 0x0171: outDesc = "System Too Lean";   break;
        case 0x0172: outDesc = "System Too Rich";   break;
        case 0x0102: outDesc = "MAF Circuit Low";   break;
        case 0x0113: outDesc = "IAT Circuit High";  break;
        case 0x0118: outDesc = "ECT Circuit High";  break;
        case 0x0122: outDesc = "TPS Circuit Low";   break;
        case 0x0134: outDesc = "O2 Sensor No Act";  break;
        case 0x0420: outDesc = "Catalyst Eff Low";  break;
        case 0x0500: outDesc = "VSS Malfunction";   break;
        case 0x0562: outDesc = "System Volt Low";   break;
        case 0xC100: outDesc = "Lost Comm ECM/PCM"; break;
        case 0xC121: outDesc = "Lost Comm ABS";     break;
        default:
            if (sysIdx == 0)      outDesc = "Powertrain Fault";
            else if (sysIdx == 1) outDesc = "Chassis Fault";
            else if (sysIdx == 2) outDesc = "Body Fault";
            else                  outDesc = "Network Fault";
            break;
    }
}

uint16_t LcdExplorer::EncodeDtcInput() const {
    uint16_t sysBits = static_cast<uint16_t>(_dtcSysIndex & 0x03) << 14;
    uint16_t d1 = 0;
    uint16_t rest = 0;

    if (_dtcDigitsLen >= 1 && _dtcDigits[0] >= '0' && _dtcDigits[0] <= '3') {
        d1 = static_cast<uint16_t>(_dtcDigits[0] - '0') << 12;
    }
    for (uint8_t i = 1; i < _dtcDigitsLen && i < 4; ++i) {
        char c = _dtcDigits[i];
        uint16_t nib = 0;
        if (c >= '0' && c <= '9') nib = c - '0';
        else if (c >= 'A' && c <= 'F') nib = c - 'A' + 10;
        rest |= (nib << ((3 - i) * 4));
    }
    return sysBits | d1 | rest;
}

void LcdExplorer::DrawScreenDtcList() {
    _lcdGraphics.FillRectangle(0, 0, ST7789_WIDTH, 28, UI_COLOR_BG_PANEL);
    _lcdGraphics.DrawHorizontalLine(0, ST7789_WIDTH - 1, 28, UI_COLOR_BORDER);

    uint16_t prevBg = _lcdGraphics.GetBackgroundColor();
    _lcdGraphics.SetBackgroundColor(UI_COLOR_BG_PANEL);

    const char* title = "S03 CONFIRMED [B]";
    uint16_t titleColor = UI_COLOR_ACCENT_RED;
    uint8_t dtcCount = 0;

    if (_dtcServiceTab == 1) {
        title = "S07 PENDING [B]";
        titleColor = UI_COLOR_ACCENT_CYAN;
        dtcCount = _arbiter ? _arbiter->GetPendingDtcCount() : 0;
    } else if (_dtcServiceTab == 2) {
        title = "S0A PERMANENT [B]";
        titleColor = UI_COLOR_ACCENT_GREEN;
        dtcCount = _arbiter ? _arbiter->GetPermanentDtcCount() : 0;
    } else {
        dtcCount = _arbiter ? _arbiter->GetDtcCount() : 0;
    }

    _lcdGraphics.SetCursor(8, 6);
    _lcdGraphics.WriteString((char*)title, titleColor);

    char cntBuf[16];
    snprintf(cntBuf, sizeof(cntBuf), "%u / %u", dtcCount, OBD_ARBITER_MAX_DTCS);
    _lcdGraphics.SetCursor(ST7789_WIDTH - 56, 6);
    _lcdGraphics.WriteString(cntBuf, UI_COLOR_TEXT_MAIN);

    _lcdGraphics.SetBackgroundColor(prevBg);

    RenderVisibleDtcCards();

    _lcdGraphics.FillRectangle(0, 200, ST7789_WIDTH, ST7789_HEIGHT - 200, UI_COLOR_BG_PANEL);
    _lcdGraphics.DrawHorizontalLine(0, ST7789_WIDTH - 1, 200, UI_COLOR_BORDER);

    lcdButton backBtn  = { 8,   102, 206, 233, UI_COLOR_ACCENT_CYAN,  UI_COLOR_ACCENT_CYAN,  (char*)"BACK [#]" };
    lcdButton addBtn   = { 110, 208, 206, 233, UI_COLOR_ACCENT_GREEN, UI_COLOR_ACCENT_GREEN, (char*)"ADD [A]" };
    lcdButton clearBtn = { 216, 311, 206, 233, UI_COLOR_ACCENT_RED,   UI_COLOR_ACCENT_RED,   (char*)"CLR [C]" };

    _ButtonDrawerAnimator.DrawButton(backBtn, UI_COLOR_BG_PANEL);
    _ButtonDrawerAnimator.DrawButton(addBtn, UI_COLOR_BG_PANEL);
    _ButtonDrawerAnimator.DrawButton(clearBtn, UI_COLOR_BG_PANEL);
}

void LcdExplorer::RenderVisibleDtcCards() {
    _lcdGraphics.FillRectangle(0, 30, ST7789_WIDTH, 169, UI_COLOR_BG_APP);

    uint8_t count = 0;
    if (_arbiter) {
        if (_dtcServiceTab == 0)      count = _arbiter->GetDtcCount();
        else if (_dtcServiceTab == 1) count = _arbiter->GetPendingDtcCount();
        else                          count = _arbiter->GetPermanentDtcCount();
    }

    if (count == 0) {
        _lcdGraphics.SetTextPosition(Sixth, 10);
        _lcdGraphics.WriteString((char*)"No DTCs (Press [A] to add)", UI_COLOR_TEXT_MUTED);
        return;
    }

    if (_selectedDtcIndex >= count) _selectedDtcIndex = count - 1;
    if (_selectedDtcIndex < _dtcScrollOffset) {
        _dtcScrollOffset = _selectedDtcIndex;
    } else if (_selectedDtcIndex >= _dtcScrollOffset + 5) {
        _dtcScrollOffset = _selectedDtcIndex - 4;
    }

    uint8_t visibleCount = ((count - _dtcScrollOffset) > 5) ? 5 : (count - _dtcScrollOffset);
    for (uint8_t i = 0; i < visibleCount; i++) {
        uint8_t realIdx = _dtcScrollOffset + i;
        uint16_t word = 0;
        if (_dtcServiceTab == 0)      word = _arbiter->GetDtcByIndex(realIdx);
        else if (_dtcServiceTab == 1) word = _arbiter->GetPendingDtcByIndex(realIdx);
        else                          word = _arbiter->GetPermanentDtcByIndex(realIdx);

        char codeStr[8];
        const char* descStr = "";
        FormatDtcCode(word, codeStr, descStr);

        _ButtonDrawerAnimator.DrawDtcCard(i, realIdx + 1, codeStr, descStr, (realIdx == _selectedDtcIndex));
    }
}

void LcdExplorer::DrawScreenDtcAddModal() {
    static const char kSysChars[4] = { 'P', 'C', 'B', 'U' };
    static const char* kSysHints[4] = {
        "System: P (Powertrain)",
        "System: C (Chassis)",
        "System: B (Body)",
        "System: U (Network)"
    };

    char preview[20];
    char d0 = (_dtcDigitsLen >= 1) ? _dtcDigits[0] : '_';
    char d1 = (_dtcDigitsLen >= 2) ? _dtcDigits[1] : '_';
    char d2 = (_dtcDigitsLen >= 3) ? _dtcDigits[2] : '_';
    char d3 = (_dtcDigitsLen >= 4) ? _dtcDigits[3] : '_';

    snprintf(preview, sizeof(preview), "Code:  %c %c %c %c %c", kSysChars[_dtcSysIndex & 0x03], d0, d1, d2, d3);
    _ButtonDrawerAnimator.DrawDtcAddModal(preview, kSysHints[_dtcSysIndex & 0x03]);
}

void LcdExplorer::DrawScreenVehicleInfo() {
    // 1. Шапка 28px
    _lcdGraphics.FillRectangle(0, 0, ST7789_WIDTH, 28, UI_COLOR_BG_PANEL);
    _lcdGraphics.DrawHorizontalLine(0, ST7789_WIDTH - 1, 28, UI_COLOR_BORDER);

    uint16_t prevBg = _lcdGraphics.GetBackgroundColor();
    _lcdGraphics.SetBackgroundColor(UI_COLOR_BG_PANEL);

    _lcdGraphics.SetCursor(8, 6);
    _lcdGraphics.WriteString((char*)"SERVICE 09 - VEHICLE INFO", UI_COLOR_ACCENT_CYAN);

    const ArbiterService09Data s09 = _arbiter ? _arbiter->GetService09Data() : ArbiterService09Data{};
    uint8_t activeCnt = (s09.hasVin ? 1 : 0) +
                        (s09.hasCalid ? 1 : 0) +
                        (s09.hasCvn ? 1 : 0) +
                        (s09.hasEcuName ? 1 : 0);

    char cntBuf[16];
    snprintf(cntBuf, sizeof(cntBuf), "%u / 4 PID", activeCnt);
    _lcdGraphics.SetCursor(ST7789_WIDTH - 72, 6);
    _lcdGraphics.WriteString(cntBuf, UI_COLOR_ACCENT_GREEN);

    // Хелпер для копирования фиксированной ASCII-строки с обрезкой пробелов справа
    auto copyTrimmedAscii = [](const uint8_t* src, uint8_t len, char* dst, size_t dstSize) {
        size_t copyLen = (len < dstSize - 1) ? len : (dstSize - 1);
        memcpy(dst, src, copyLen);
        dst[copyLen] = '\0';
        for (int i = static_cast<int>(copyLen) - 1; i >= 0; --i) {
            if (dst[i] == ' ' || dst[i] == '\0') dst[i] = '\0';
            else break;
        }
    };

    char val02[24] = "N/A";
    char val04[24] = "N/A";
    char val06[24] = "N/A";
    char val0A[24] = "N/A";

    if (s09.hasVin)     copyTrimmedAscii(s09.vin, 17, val02, sizeof(val02));
    if (s09.hasCalid)   copyTrimmedAscii(s09.calid, 16, val04, sizeof(val04));
    if (s09.hasCvn)     snprintf(val06, sizeof(val06), "%02X %02X %02X %02X", s09.cvn[0], s09.cvn[1], s09.cvn[2], s09.cvn[3]);
    if (s09.hasEcuName) copyTrimmedAscii(s09.ecuName, 20, val0A, sizeof(val0A));

    struct RowMeta {
        const char* tag;
        const char* value;
        bool        active;
    };

    const RowMeta rows[4] = {
        { "[02] VIN:",   val02, s09.hasVin },
        { "[04] CALID:", val04, s09.hasCalid },
        { "[06] CVN:",   val06, s09.hasCvn },
        { "[0A] ECU:",   val0A, s09.hasEcuName }
    };

    // 2. Четыре карточки параметров в рабочей области (Y = 33..195, шаг 41px, высота 37px)
    for (uint8_t i = 0; i < 4; ++i) {
        uint16_t y = 33 + i * 41;
        _lcdGraphics.FillRectangle(8, y, ST7789_WIDTH - 16, 37, UI_COLOR_BG_PANEL);
        _lcdGraphics.DrawRectangle(8, y, ST7789_WIDTH - 9, y + 36, UI_COLOR_BORDER);

        _lcdGraphics.SetCursor(14, y + 4);
        _lcdGraphics.WriteString((char*)rows[i].tag, UI_COLOR_TEXT_MUTED);

        _lcdGraphics.SetCursor(14, y + 19);
        _lcdGraphics.WriteString((char*)rows[i].value, rows[i].active ? UI_COLOR_TEXT_MAIN : UI_COLOR_TEXT_MUTED);
    }

    _lcdGraphics.SetBackgroundColor(prevBg);

    // 3. Подвал с кнопкой возврата BACK [#]
    _lcdGraphics.FillRectangle(0, 200, ST7789_WIDTH, ST7789_HEIGHT - 200, UI_COLOR_BG_PANEL);
    _lcdGraphics.DrawHorizontalLine(0, ST7789_WIDTH - 1, 200, UI_COLOR_BORDER);

    lcdButton backBtn = { 12, 152, 206, 233, UI_COLOR_ACCENT_CYAN, UI_COLOR_ACCENT_CYAN, (char*)"BACK [#]" };
    _ButtonDrawerAnimator.DrawButton(backBtn, UI_COLOR_BG_PANEL);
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

void LcdExplorer::DrawScreenFreezeFrame() {
    _lcdGraphics.FillRectangle(0, 0, ST7789_WIDTH, 28, UI_COLOR_BG_PANEL);
    _lcdGraphics.DrawHorizontalLine(0, ST7789_WIDTH - 1, 28, UI_COLOR_BORDER);

    uint16_t prevBg = _lcdGraphics.GetBackgroundColor();
    _lcdGraphics.SetBackgroundColor(UI_COLOR_BG_PANEL);

    _lcdGraphics.SetCursor(8, 6);
    _lcdGraphics.WriteString((char*)"SERVICE 02 - FREEZE FRAME", UI_COLOR_ACCENT_CYAN);

    if (_arbiter && _arbiter->HasFreezeFrameData() && _arbiter->GetFreezeFrameData().triggerDtc != 0) {
        char dtcStr[8];
        const char* unusedDesc = "";
        FormatDtcCode(_arbiter->GetFreezeFrameData().triggerDtc, dtcStr, unusedDesc);

        char badge[16];
        snprintf(badge, sizeof(badge), "[%s]", dtcStr);
        _lcdGraphics.SetCursor(ST7789_WIDTH - 64, 6);
        _lcdGraphics.WriteString(badge, UI_COLOR_ACCENT_RED);
    } else {
        _lcdGraphics.SetCursor(ST7789_WIDTH - 56, 6);
        _lcdGraphics.WriteString((char*)"EMPTY", UI_COLOR_TEXT_MUTED);
    }

    _lcdGraphics.SetBackgroundColor(prevBg);

    RenderVisibleFreezeFrameCards();

    // Подвал с кнопкой возврата
    _lcdGraphics.FillRectangle(0, 200, ST7789_WIDTH, ST7789_HEIGHT - 200, UI_COLOR_BG_PANEL);
    _lcdGraphics.DrawHorizontalLine(0, ST7789_WIDTH - 1, 200, UI_COLOR_BORDER);

    lcdButton backBtn = { 16, 303, 206, 233, UI_COLOR_ACCENT_CYAN, UI_COLOR_ACCENT_CYAN, (char*)"BACK TO PIDs [#]" };
    _ButtonDrawerAnimator.DrawButton(backBtn, UI_COLOR_BG_PANEL);
}

void LcdExplorer::RenderVisibleFreezeFrameCards() {
    _lcdGraphics.FillRectangle(0, 30, ST7789_WIDTH, 169, UI_COLOR_BG_APP);

    if (!_arbiter || !_arbiter->HasFreezeFrameData() || _arbiter->GetFreezeFrameData().entriesCount == 0) {
        _lcdGraphics.SetTextPosition(Sixth, 11);
        _lcdGraphics.WriteString((char*)"No Freeze Frame data", UI_COLOR_TEXT_MUTED);
        return;
    }

    const ArbiterFreezeFrameData& ff = _arbiter->GetFreezeFrameData();
    uint8_t count = ff.entriesCount;

    if (_selectedFfIndex >= count) _selectedFfIndex = count - 1;
    if (_selectedFfIndex < _ffScrollOffset) {
        _ffScrollOffset = _selectedFfIndex;
    } else if (_selectedFfIndex >= _ffScrollOffset + 5) {
        _ffScrollOffset = _selectedFfIndex - 4;
    }

    uint8_t visibleCount = ((count - _ffScrollOffset) > 5) ? 5 : (count - _ffScrollOffset);
    for (uint8_t i = 0; i < visibleCount; i++) {
        uint8_t realIdx = _ffScrollOffset + i;
        const ArbiterFreezeFrameEntry& entry = ff.entries[realIdx];

        const char* pidName = "FF PID";
        char valBuf[20];
        FormatPidHumanReadable(entry.pid, entry.value, entry.dataLen, pidName, valBuf, sizeof(valBuf));

        _ButtonDrawerAnimator.DrawPidDetailCard(
            i,
            entry.pid,
            pidName,
            valBuf,
            (realIdx == _selectedFfIndex)
        );
    }
}

void LcdExplorer::DrawScreenDiagMonitors() {
    _lcdGraphics.FillRectangle(0, 0, ST7789_WIDTH, 28, UI_COLOR_BG_PANEL);
    _lcdGraphics.DrawHorizontalLine(0, ST7789_WIDTH - 1, 28, UI_COLOR_BORDER);

    uint16_t prevBg = _lcdGraphics.GetBackgroundColor();
    _lcdGraphics.SetBackgroundColor(UI_COLOR_BG_PANEL);

    const char* title = (_monServiceTab == 0) ? "S05 O2 SENSORS [B]" : "S06 ON-BOARD MON [B]";
    uint8_t totalItems = 0;
    if (_arbiter) {
        totalItems = (_monServiceTab == 0) ? _arbiter->GetService05Count() : _arbiter->GetService06Count();
    }

    _lcdGraphics.SetCursor(8, 6);
    _lcdGraphics.WriteString((char*)title, UI_COLOR_ACCENT_CYAN);

    char cntBuf[16];
    snprintf(cntBuf, sizeof(cntBuf), "%u items", totalItems);
    _lcdGraphics.SetCursor(ST7789_WIDTH - 64, 6);
    _lcdGraphics.WriteString(cntBuf, UI_COLOR_ACCENT_GREEN);

    _lcdGraphics.SetBackgroundColor(prevBg);

    RenderVisibleMonitorCards();

    _lcdGraphics.FillRectangle(0, 200, ST7789_WIDTH, ST7789_HEIGHT - 200, UI_COLOR_BG_PANEL);
    _lcdGraphics.DrawHorizontalLine(0, ST7789_WIDTH - 1, 200, UI_COLOR_BORDER);

    lcdButton backBtn = { 12, 152, 206, 233, UI_COLOR_ACCENT_CYAN, UI_COLOR_ACCENT_CYAN, (char*)"BACK [#]" };
    lcdButton tabBtn  = { 167, 307, 206, 233, UI_COLOR_ACCENT_GREEN, UI_COLOR_ACCENT_GREEN, (char*)"S05 / S06 [B]" };

    _ButtonDrawerAnimator.DrawButton(backBtn, UI_COLOR_BG_PANEL);
    _ButtonDrawerAnimator.DrawButton(tabBtn, UI_COLOR_BG_PANEL);
}

void LcdExplorer::RenderVisibleMonitorCards() {
    _lcdGraphics.FillRectangle(0, 30, ST7789_WIDTH, 169, UI_COLOR_BG_APP);
    if (!_arbiter) return;

    uint8_t totalItems = (_monServiceTab == 0) ? _arbiter->GetService05Count() : _arbiter->GetService06Count();
    if (totalItems == 0) {
        _lcdGraphics.SetTextPosition(Sixth, 11);
        _lcdGraphics.WriteString((char*)"No data for this service", UI_COLOR_TEXT_MUTED);
        return;
    }

    if (_selectedMonIndex >= totalItems) _selectedMonIndex = totalItems - 1;
    if (_selectedMonIndex < _monScrollOffset) {
        _monScrollOffset = _selectedMonIndex;
    } else if (_selectedMonIndex >= _monScrollOffset + 5) {
        _monScrollOffset = _selectedMonIndex - 4;
    }

    uint8_t visibleCount = ((totalItems - _monScrollOffset) > 5) ? 5 : (totalItems - _monScrollOffset);

    for (uint8_t i = 0; i < visibleCount; ++i) {
        uint8_t realIdx = _monScrollOffset + i;
        bool isSel = (realIdx == _selectedMonIndex);

        if (_monServiceTab == 0) {
            // Service 05: O2 Sensor Monitoring (B1S1 / B1S2)
            const auto* entry = _arbiter->GetService05EntryByIndex(realIdx);
            if (!entry) continue;

            char nameBuf[24];
            snprintf(nameBuf, sizeof(nameBuf), "O2 B1S%u TID%02X", entry->sensorId, entry->tid);

            char valBuf[20];
            if ((entry->tid >= 0x01 && entry->tid <= 0x04) || entry->tid == 0x07 || entry->tid == 0x08) {
                uint16_t mv = static_cast<uint16_t>(entry->value) * 5;
                snprintf(valBuf, sizeof(valBuf), "%u.%03u V", mv / 1000, mv % 1000);
            } else if (entry->tid == 0x0A) {
                snprintf(valBuf, sizeof(valBuf), "%u ms", static_cast<uint16_t>(entry->value) * 10);
            } else {
                snprintf(valBuf, sizeof(valBuf), "%u ms", static_cast<uint16_t>(entry->value) * 4);
            }

            _ButtonDrawerAnimator.DrawPidDetailCard(i, entry->tid, nameBuf, valBuf, isSel);
        } else {
            // Service 06: On-Board Monitoring (MID / TID / PASS or FAIL)
            const auto* test = _arbiter->GetService06TestByIndex(realIdx);
            if (!test) continue;

            char nameBuf[24];
            snprintf(nameBuf, sizeof(nameBuf), "M:%02X T:%02X", test->mid, test->tid);

            bool isPass = (test->val >= test->min && test->val <= test->max);
            char valBuf[20];
            snprintf(valBuf, sizeof(valBuf), "%u [%s]", test->val, isPass ? "PASS" : "FAIL");

            _ButtonDrawerAnimator.DrawPidDetailCard(i, test->mid, nameBuf, valBuf, isSel);
        }
    }
}

void LcdExplorer::ExecuteRemoteWebCmd(uint8_t cmd, uint16_t arg) {
    if (!_arbiter) return;

    switch (cmd) {
        case 0x01: { // Загрузка слота по индексу arg
            uint8_t count = _noFsStorage.GetNumberOfUids();
            if (arg < count) {
                _selectedSlotIndex = static_cast<uint8_t>(arg);
                uint32_t uid = _noFsStorage.GetFileUids().at(_selectedSlotIndex);
                if (_arbiter->LoadConfigFromStorage(_noFsStorage, uid)) {
                    _selectedPidIndex = 0;
                    _pidScrollOffset = 0;
                    _isConfigDirty = false;
                    _lcdStateMachine->SetState(LcdOutState::SlotDetailsView);
                    _needRedraw = true;
                }
            }
        } break;

        case 0x02: { // Вброс кода ошибки DTC (arg = 16-битный код, напр. 0x0301)
            if (_arbiter->AddDtc(arg)) {
                _needRedraw = true;
            }
        } break;

        case 0x03: { // Сброс всех ошибок DTC
            _arbiter->ClearAllDtcs();
            _needRedraw = true;
        } break;

        case 0x04: { // Пауза / Старт динамики
            if (_arbiter->HasDynamicPids()) {
                _arbiter->SetDynamicEnabled(!_arbiter->IsDynamicEnabled());
                _needRedraw = true;
            }
        } break;

        default:
            break;
    }
}
