
#include <cstring>
#include "ButtonDrawerAnimator.hpp"

#if (_BDA_USE_FREERTOS == 1)
#define BtnDriverAnimatorDelay(delay)   osDelay(delay)
#include "cmsis_os.h"
#else
#define BtnDriverAnimatorDelay(delay)   HAL_Delay(delay)
#endif

extern OBDIICanInterfaceRespondent _oBDIICanInterfaceRespondent;

void ButtonDrawerAnimator::Init() {
	_lcdButtons.lcdViewButton.color = UI_COLOR_ACCENT_CYAN;
	_lcdButtons.lcdDeleteButton.color = UI_COLOR_ACCENT_RED;
	_lcdButtons.lcdCancelButton.color = UI_COLOR_TEXT_MUTED;
	_lcdButtons.lcdConfirmButton.color = UI_COLOR_ACCENT_RED;
	 
	_lcdButtons.lcdViewButton.highlightedColor = UI_COLOR_ACCENT_CYAN;
	_lcdButtons.lcdDeleteButton.highlightedColor = UI_COLOR_ACCENT_RED;
	_lcdButtons.lcdCancelButton.highlightedColor = UI_COLOR_ACCENT_CYAN;
	_lcdButtons.lcdConfirmButton.highlightedColor = UI_COLOR_ACCENT_RED;

	_fileDeleteModal.buttonLeft = _lcdButtons.lcdConfirmButton;
	_fileDeleteModal.buttonRight = _lcdButtons.lcdCancelButton;

	_statusConnected.startx = 188;
	_statusConnected.finishx = 317;
	_statusConnected.starty = 2;
	_statusConnected.finishy = _lcdGraphics->GetCurrentFontHeight() + 4;
	_statusConnected.varText = " ";
	_statusConnected.color = UI_COLOR_ACCENT_GREEN;
	_statusConnected.warningColor = UI_COLOR_ACCENT_RED;
	return;
}

void ButtonDrawerAnimator::DrawSlotCard(uint8_t cardIndex, uint8_t slotNum, const std::string& title, uint32_t uid, 
		bool isSelected, bool isLoaded) {
	const uint8_t startY = 34 + (cardIndex * 31); // 27px высота карточки + 4px отступ
	const uint8_t height = 27;
	const uint16_t startX = 8;
	const uint16_t width = ST7789_WIDTH - 16; // 304px

	uint16_t cardBg = isSelected ? UI_COLOR_BG_BADGE : UI_COLOR_BG_CARD;
	uint16_t borderColor = isSelected ? UI_COLOR_ACCENT_CYAN : UI_COLOR_BORDER;
	uint16_t titleColor = isSelected ? UI_COLOR_ACCENT_CYAN : UI_COLOR_TEXT_MAIN;
	uint16_t idxColor = isSelected ? UI_COLOR_ACCENT_CYAN : UI_COLOR_TEXT_MUTED;

	_lcdGraphics->FillRoundRect(startX, startY, width, height, 7, cardBg);
	_lcdGraphics->DrawRoundRect(startX, startY, width, height, 7, borderColor);

	uint16_t prevBg = _lcdGraphics->GetBackgroundColor();
	_lcdGraphics->SetBackgroundColor(cardBg);

	uint8_t textY = startY + ((height - _lcdGraphics->GetCurrentFontHeight()) / 2);

	// 1. Индекс слота [01]
	char idxBuf[8];
	snprintf(idxBuf, sizeof(idxBuf), "[%02u]", slotNum);
	_lcdGraphics->SetCursor(startX + 8, textY);
	_lcdGraphics->WriteString(idxBuf, idxColor);

	// 2. Марка и модель (обрезаем до 16 символов, чтобы не наезжало на UID справа)
	std::string shortTitle = title;
	if (shortTitle.length() > 17) {
		shortTitle.resize(17);
	}
	_lcdGraphics->SetCursor(startX + 46, textY);
	_lcdGraphics->WriteString((char*)shortTitle.c_str(), titleColor);

	// 3. Правая часть: индикатор [ACTIVE] для загруженного в эмулятор слота или UID для остальных
	if (isLoaded) {
		const char* activeTag = "[ACTIVE]";
		_lcdGraphics->SetCursor(startX + width - 86, textY);
		_lcdGraphics->WriteString((char*)activeTag, UI_COLOR_ACCENT_GREEN);
	} else {
		char uidBuf[16];
		snprintf(uidBuf, sizeof(uidBuf), "0x%08lX", (unsigned long)uid);
		_lcdGraphics->SetCursor(startX + width - 98, textY);
		_lcdGraphics->WriteString(uidBuf, isSelected ? UI_COLOR_TEXT_MAIN : UI_COLOR_TEXT_MUTED);
	}
	if (isSelected) {
		_lcdGraphics->SetCursor(startX + width - 14, textY);
		_lcdGraphics->WriteChar('>', UI_COLOR_ACCENT_CYAN);
	}
	_lcdGraphics->SetBackgroundColor(prevBg);
}

void ButtonDrawerAnimator::DrawPidDetailCard(uint8_t cardIndex, uint8_t pid, const char* name, const char* formattedValue, bool isSelected) {
	const uint8_t  startY = 34 + (cardIndex * 31);
	const uint8_t  height = 27;
	const uint16_t startX = 8;
	const uint16_t width  = ST7789_WIDTH - 16; // 304px

	uint16_t cardBg      = isSelected ? UI_COLOR_BG_BADGE : UI_COLOR_BG_CARD;
	uint16_t borderColor = isSelected ? UI_COLOR_ACCENT_CYAN : UI_COLOR_BORDER;
	uint16_t nameColor   = isSelected ? UI_COLOR_TEXT_MAIN : UI_COLOR_TEXT_MUTED;

	_lcdGraphics->FillRoundRect(startX, startY, width, height, 5, cardBg);
	_lcdGraphics->DrawRoundRect(startX, startY, width, height, 5, borderColor);

	uint16_t prevBg = _lcdGraphics->GetBackgroundColor();
	_lcdGraphics->SetBackgroundColor(cardBg);

	uint8_t textY = startY + ((height - _lcdGraphics->GetCurrentFontHeight()) / 2);

	// 1. HEX-код PID: [05]
	char hexBuf[8];
	snprintf(hexBuf, sizeof(hexBuf), "[%02X]", pid);
	_lcdGraphics->SetCursor(startX + 8, textY);
	_lcdGraphics->WriteString(hexBuf, UI_COLOR_ACCENT_CYAN);

	// 2. Короткое название параметра (до 18 символов = 144px)
	char shortName[20];
	snprintf(shortName, sizeof(shortName), "%.18s", name);
	_lcdGraphics->SetCursor(startX + 46, textY);
	_lcdGraphics->WriteString(shortName, nameColor);

	// 3. Расшифрованное физическое значение справа (прижато к правому краю карточки)
	uint16_t valLen = strlen(formattedValue);
	uint16_t valPx  = valLen * _lcdGraphics->GetCurrentFontWidth();
	uint16_t valX   = (startX + width - 8 > valPx) ? (startX + width - 8 - valPx) : (startX + 194);
	_lcdGraphics->SetCursor(valX, textY);
	_lcdGraphics->WriteString((char*)formattedValue, UI_COLOR_ACCENT_GREEN);

	_lcdGraphics->SetBackgroundColor(prevBg);
}

void ButtonDrawerAnimator::DrawButton(lcdButton button, uint16_t bgColor) {
	uint16_t w = button.finishx - button.startx + 1;
	uint8_t h = button.finishy - button.starty + 1;
	_lcdGraphics->FillRoundRect(button.startx, button.starty, w, h, 7, bgColor);
	_lcdGraphics->DrawRoundRect(button.startx, button.starty, w, h, 7, button.color);

	uint16_t prevBg = _lcdGraphics->GetBackgroundColor();
	_lcdGraphics->SetBackgroundColor(bgColor);

	// Если кнопка залита акцентным цветом (в фокусе или нажата) — текст делаем тёмным для максимального контраста
	bool isHighlighted = (bgColor == button.highlightedColor);
	uint16_t textColor = isHighlighted ? UI_COLOR_BG_APP : button.color;

	_lcdGraphics->SetCursor(
		button.startx + ((button.finishx - button.startx - (strlen(button.name) * _lcdGraphics->GetCurrentFontWidth())) / 2),
		button.starty + ((button.finishy - button.starty - _lcdGraphics->GetCurrentFontHeight()) / 2)
	);
	_lcdGraphics->WriteString(button.name, textColor);

	_lcdGraphics->SetBackgroundColor(prevBg);
	return;
}

void ButtonDrawerAnimator::AnimateButton(lcdButton button) {
	DrawReversedButton(button);
	BtnDriverAnimatorDelay(120);
	DrawButton(button, UI_COLOR_BG_APP);
	return;
}

void ButtonDrawerAnimator::DrawReversedButton(lcdButton button) {
	DrawButton(button, button.highlightedColor);
	return;
}

void ButtonDrawerAnimator::ChooseButton(lcdButton button) {
	return DrawReversedButton(button);
}

void ButtonDrawerAnimator::HighLightRow(LCD_Line row, std::string text) {
	uint8_t h = _lcdGraphics->GetCurrentFontHeight();
	uint8_t y = h * row;

	_lcdGraphics->FillRectangle(4, y, ST7789_WIDTH - 8, h, UI_COLOR_BG_BADGE);
	_lcdGraphics->DrawRectangle(4, ST7789_WIDTH - 5, y, y + h - 1, UI_COLOR_ACCENT_CYAN);

	uint16_t prevBg = _lcdGraphics->GetBackgroundColor();
	_lcdGraphics->SetBackgroundColor(UI_COLOR_BG_BADGE);

	_lcdGraphics->SetTextPosition(row, 1);
	_lcdGraphics->WriteChar('>', UI_COLOR_ACCENT_CYAN);

	_lcdGraphics->SetTextPosition(row, 3);
	_lcdGraphics->WriteString(text.data(), UI_COLOR_ACCENT_CYAN);

	_lcdGraphics->SetBackgroundColor(prevBg);
	return;
}

void ButtonDrawerAnimator::HighLightRowArea(LCD_Line row, std::string text) {
	uint16_t w = (_lcdGraphics->GetCurrentFontWidth() * 2 + _lcdGraphics->GetCurrentFontWidth() * text.length() - 
				_lcdGraphics->GetCurrentFontWidth() * 2 - 1);
	uint8_t h = ((_lcdGraphics->GetCurrentFontHeight() + (row * _lcdGraphics->GetCurrentFontHeight())) - 1) - 
					(_lcdGraphics->GetCurrentFontHeight() * row);
	_lcdGraphics->FillRectangle(_lcdGraphics->GetCurrentFontWidth() * 2 - 1, //startx
								_lcdGraphics->GetCurrentFontHeight() * row,		//starty
								w, h, GetHighlightColor());

	return;
}

void ButtonDrawerAnimator::DrawModal(modal modal) {
	const uint8_t radius = 7;
	const uint8_t headerHeight = 24;
	const uint8_t footerTopY = modal.buttonLeft.starty - 8;

	uint16_t mw = modal.borderEndx - modal.borderStartx + 1;
	uint8_t  mh = modal.borderFinishy - modal.borderStarty + 1;

	// 1. Основная скруглённая подложка модального окна
	_lcdGraphics->FillRoundRect(modal.borderStartx, modal.borderStarty, mw, mh, radius, UI_COLOR_BG_PANEL);

	// 2. Скруглённая шапка (перекрываем нижний стык шапки фоном панели, чтобы скругление осталось только сверху)
	_lcdGraphics->FillRoundRect(modal.borderStartx + 1, modal.borderStarty + 1, mw - 2, headerHeight, radius - 1, UI_COLOR_BG_APP);
	FillArea(modal.borderStartx + 1, modal.borderEndx - 1, modal.borderStarty + headerHeight - radius, modal.borderStarty + headerHeight, UI_COLOR_BG_APP);
	_lcdGraphics->DrawHorizontalLine(modal.borderStartx + 1, modal.borderEndx - 1, modal.borderStarty + headerHeight, UI_COLOR_BORDER);

	// 3. Скруглённый подвал (перекрываем верхний стык подвала, чтобы скругление осталось только снизу)
	uint8_t footerH = modal.borderFinishy - footerTopY;
	_lcdGraphics->FillRoundRect(modal.borderStartx + 1, footerTopY, mw - 2, footerH, radius - 1, UI_COLOR_BG_APP);
	FillArea(modal.borderStartx + 1, modal.borderEndx - 1, footerTopY, footerTopY + radius, UI_COLOR_BG_APP);
	_lcdGraphics->DrawHorizontalLine(modal.borderStartx + 1, modal.borderEndx - 1, footerTopY, UI_COLOR_BORDER);

	// 4. Текст заголовка и вопроса
	uint16_t prevBg = _lcdGraphics->GetBackgroundColor();

	_lcdGraphics->SetBackgroundColor(UI_COLOR_BG_APP);
	_lcdGraphics->SetCursor(modal.borderStartx + 10, modal.borderStarty + 4);
	_lcdGraphics->WriteString((char*)"DELETE CONFIG", UI_COLOR_ACCENT_RED);

	_lcdGraphics->SetBackgroundColor(UI_COLOR_BG_PANEL);
	uint16_t textWidth = strlen(modal.text) * _lcdGraphics->GetCurrentFontWidth();
	uint16_t textX = modal.borderStartx + ((mw - textWidth) / 2);
	uint8_t bodyTop = modal.borderStarty + headerHeight;
	uint8_t textY = bodyTop + ((footerTopY - bodyTop - _lcdGraphics->GetCurrentFontHeight()) / 2);

	_lcdGraphics->SetCursor(textX, textY);
	_lcdGraphics->WriteString(modal.text, UI_COLOR_TEXT_MAIN);

	_lcdGraphics->SetBackgroundColor(prevBg);

	// 5. Кнопки в подвале
	DrawButton(modal.buttonLeft, UI_COLOR_BG_APP);
	DrawButton(modal.buttonRight, UI_COLOR_BG_APP);

	// 6. Внешний скруглённый контур рисуем ПОСЛЕДНИМ, чтобы он не затирался заливками
	_lcdGraphics->DrawRoundRect(modal.borderStartx, modal.borderStarty, mw, mh, radius, UI_COLOR_BORDER);
	return;
}

lcdButtons ButtonDrawerAnimator::GetLcdButtons() {
		return _lcdButtons;
}

lcdButton ButtonDrawerAnimator::GetButtonByName(char* name) {
	lcdButton button = {0, 0, 0, 0, 0, 0, ""};
	if (!strcmp(name, "View")) {
		return _lcdButtons.lcdViewButton;
	} 
	else if (!strcmp(name, "Delete")) {
		return _lcdButtons.lcdDeleteButton;
	}
	else if (!strcmp(name, "Cancel")) {
		return _lcdButtons.lcdCancelButton;
	}
	else if (!strcmp(name, "Confirm")) {
		return _lcdButtons.lcdConfirmButton;
	}
	return button;
}

uint16_t ButtonDrawerAnimator::GetReversedColor(uint16_t color) {
	if (color == _colors.GREEN) {
		return _colors.BLACK;
	} else {
		return _colors.GREEN;
	}
	return _colors.GREEN;
}

uint16_t ButtonDrawerAnimator::GetHighlightColor() {
	return _lcdGraphics->GetHighlightColor();
}

void ButtonDrawerAnimator::ShowConnectedTo(RadioConnectionDataSource dataSource, status status) {
	// Компактный бейдж статуса строго внутри 28px-шапки (y: 4..24)
	const uint16_t boxX1 = 192;
	const uint16_t boxX2 = 313;
	const uint8_t  boxY1 = 4;
	const uint8_t  boxY2 = 24;
	const uint16_t boxW  = boxX2 - boxX1 + 1;
	const uint8_t  boxH  = boxY2 - boxY1 + 1;

	uint16_t badgeBg = UI_COLOR_BG_APP;
	uint16_t borderColor = (dataSource == RadioConnectionDataSource::NotConnected)
		? status.warningColor
		: status.color;

	_lcdGraphics->FillRoundRect(boxX1, boxY1, boxW, boxH, 4, badgeBg);
	_lcdGraphics->DrawRoundRect(boxX1, boxY1, boxW, boxH, 4, borderColor);

	uint16_t prevBg = _lcdGraphics->GetBackgroundColor();
	_lcdGraphics->SetBackgroundColor(badgeBg);

	uint8_t textY = boxY1 + ((boxH - _lcdGraphics->GetCurrentFontHeight()) / 2);

	if (dataSource == RadioConnectionDataSource::NotConnected) {
		uint16_t textW = strlen(status.constText) * _lcdGraphics->GetCurrentFontWidth();
		_lcdGraphics->SetCursor(boxX1 + ((boxW - textW) / 2), textY);
		_lcdGraphics->WriteString(status.constText, status.warningColor);
		_lcdGraphics->SetBackgroundColor(prevBg);
		return;
	} else if (dataSource == RadioConnectionDataSource::CAN) {
		status.varText = (char*)"CAN";
	} else if (dataSource == RadioConnectionDataSource::Kline) {
		status.varText = (char*)"K-Line";
	} else if (dataSource == RadioConnectionDataSource::Bluetooth) {
		status.varText = (char*)"BLE";
	} else if (dataSource == RadioConnectionDataSource::USB) {
		status.varText = (char*)"USB";
	}


	char out[32];
	snprintf(out, sizeof(out), "ONLINE: %s", status.varText);
	uint16_t textW = strlen(out) * _lcdGraphics->GetCurrentFontWidth();
	_lcdGraphics->SetCursor(boxX1 + ((boxW - textW) / 2), textY);
	_lcdGraphics->WriteString(out, status.color);

	_lcdGraphics->SetBackgroundColor(prevBg);
	return;
}

void ButtonDrawerAnimator::FillArea(uint16_t startx, uint16_t finishx, uint8_t starty, uint8_t finishy, 
									uint16_t color) {
	_lcdGraphics->FillRectangle(startx, starty, (finishx - startx), (finishy - starty), color);
	return;
}

void ButtonDrawerAnimator::ClearArea(uint16_t startx, uint16_t finishx, uint8_t starty, uint8_t finishy) {
	FillArea(startx, finishx, starty, finishy, _lcdGraphics->GetBackgroundColor());
	return;
}

void ButtonDrawerAnimator::DrawConnectionBadges(uint8_t activeMask) {
	const uint16_t startX = 202; // 202 + 34 + 4 + 34 + 4 + 34 = 312 (идеально до правого края 319)
	const uint8_t  startY = 4;
	const uint16_t badgeW = 34;
	const uint8_t  badgeH = 21;
	const uint8_t  gap    = 4;

	struct BadgeItem {
		const char* label;
		bool active;
	};

	bool canActive   = (activeMask & CONN_CAN) != 0;
	bool klineActive = (activeMask & CONN_KLINE) != 0;
	bool usbActive   = (activeMask & CONN_USB) != 0;
	bool wifiActive  = (activeMask & CONN_WIFI) != 0;

	BadgeItem badges[3] = {
		{ wifiActive ? "WFI" : "USB", (usbActive || wifiActive) },
		{ (!canActive && klineActive) ? "K-L" : "CAN", (canActive || klineActive) },
		{ "BLE", (activeMask & CONN_BLE) != 0 }
	};

	uint16_t prevBg = _lcdGraphics->GetBackgroundColor();
	uint8_t textY = startY + ((badgeH - _lcdGraphics->GetCurrentFontHeight()) / 2);

	for (uint8_t i = 0; i < 3; i++) {
		uint16_t bx = startX + i * (badgeW + gap);
		uint16_t bg = badges[i].active ? UI_COLOR_BG_APP : UI_COLOR_BG_PANEL;
		uint16_t borderColor = badges[i].active ? UI_COLOR_ACCENT_GREEN : UI_COLOR_BORDER;
		uint16_t textColor = badges[i].active ? UI_COLOR_ACCENT_GREEN : UI_COLOR_TEXT_MUTED;

		_lcdGraphics->FillRoundRect(bx, startY, badgeW, badgeH, 4, bg);
		_lcdGraphics->DrawRoundRect(bx, startY, badgeW, badgeH, 4, borderColor);

		_lcdGraphics->SetBackgroundColor(bg);
		uint16_t textW = strlen(badges[i].label) * _lcdGraphics->GetCurrentFontWidth();
		_lcdGraphics->SetCursor(bx + ((badgeW - textW) / 2), textY);
		_lcdGraphics->WriteString((char*)badges[i].label, textColor);
	}

	_lcdGraphics->SetBackgroundColor(prevBg);
}

void ButtonDrawerAnimator::DrawPidEditModal(uint8_t pid, const char* name, const char* rangeHint, const char* inputStr, 
											const char* unitStr, const char* rawPreviewStr) {
	const uint16_t mx = 16;
	const uint8_t  my = 22;
	const uint16_t mw = 288;
	const uint8_t  mh = 196;
	const uint8_t  r  = 7;

	// 1. Фон карточки и шапка
	_lcdGraphics->FillRoundRect(mx, my, mw, mh, r, UI_COLOR_BG_PANEL);
	_lcdGraphics->FillRoundRect(mx + 1, my + 1, mw - 2, 24, r - 1, UI_COLOR_BG_APP);
	_lcdGraphics->FillRectangle(mx + 1, my + 18, mw - 2, 7, UI_COLOR_BG_APP);
	_lcdGraphics->DrawHorizontalLine(mx + 1, mx + mw - 2, my + 25, UI_COLOR_BORDER);

	uint16_t prevBg = _lcdGraphics->GetBackgroundColor();

	// Заголовок в шапке: [0x0C] Engine RPM
	char hdr[36];
	snprintf(hdr, sizeof(hdr), "[0x%02X] %.22s", pid, name);
	_lcdGraphics->SetBackgroundColor(UI_COLOR_BG_APP);
	_lcdGraphics->SetCursor(mx + 10, my + 5);
	_lcdGraphics->WriteString(hdr, UI_COLOR_ACCENT_CYAN);

	// 2. Диапазон допустимых физических значений
	_lcdGraphics->SetBackgroundColor(UI_COLOR_BG_PANEL);
	_lcdGraphics->SetCursor(mx + 14, my + 34);
	_lcdGraphics->WriteString((char*)rangeHint, UI_COLOR_TEXT_MUTED);

	// 3. Поле ввода числа с неоновой циановой рамкой
	const uint16_t boxX = mx + 14;
	const uint8_t  boxY = my + 56;
	const uint16_t boxW = mw - 28;
	const uint8_t  boxH = 34;

	_lcdGraphics->FillRoundRect(boxX, boxY, boxW, boxH, 5, UI_COLOR_BG_APP);
	_lcdGraphics->DrawRoundRect(boxX, boxY, boxW, boxH, 5, UI_COLOR_ACCENT_CYAN);

	char valLine[32];
	snprintf(valLine, sizeof(valLine), "%s_ %s", inputStr, unitStr);
	_lcdGraphics->SetBackgroundColor(UI_COLOR_BG_APP);
	_lcdGraphics->SetCursor(boxX + 12, boxY + 9);
	_lcdGraphics->WriteString(valLine, UI_COLOR_ACCENT_GREEN);

	// 4. Живой пересчёт в сырой код SAE J1979 (Raw: 13600 [0x3520])
	_lcdGraphics->SetBackgroundColor(UI_COLOR_BG_PANEL);
	_lcdGraphics->SetCursor(mx + 14, my + 98);
	_lcdGraphics->WriteString((char*)rawPreviewStr, UI_COLOR_ACCENT_CYAN);

	// 5. Подсказка по клавишам матрицы 4x4
	_lcdGraphics->SetCursor(mx + 14, my + 122);
	_lcdGraphics->WriteString((char*)"[0-9] Num  [D] Del  [*] +/-", UI_COLOR_TEXT_MUTED);

	// 6. Подвал модалки с кнопками [A] APPLY и [#] CANCEL
	const uint8_t footerY = my + 152;
	_lcdGraphics->DrawHorizontalLine(mx + 1, mx + mw - 2, footerY, UI_COLOR_BORDER);

	lcdButton applyBtn  = { mx + 12,  mx + 138, footerY + 7, my + mh - 8, UI_COLOR_ACCENT_GREEN, 
		UI_COLOR_ACCENT_GREEN, (char*)"[A] APPLY" };
	lcdButton cancelBtn = { mx + 150, mx + 275, footerY + 7, my + mh - 8, UI_COLOR_ACCENT_RED,   
		UI_COLOR_ACCENT_RED,   (char*)"[#] CANCEL" };

	_lcdGraphics->SetBackgroundColor(prevBg);
	_lcdGraphics->DrawRoundRect(mx, my, mw, mh, r, UI_COLOR_BORDER);

	DrawButton(applyBtn, UI_COLOR_BG_PANEL);
	DrawButton(cancelBtn, UI_COLOR_BG_PANEL);
}

void ButtonDrawerAnimator::UpdatePidCardValueOnly(uint8_t cardIndex, const char* formattedValue, bool isSelected) {
	const uint8_t  startY = 34 + (cardIndex * 31);
	const uint8_t  height = 27;
	const uint16_t startX = 8;
	const uint16_t width  = ST7789_WIDTH - 16; // 304px

	uint16_t cardBg = isSelected ? UI_COLOR_BG_BADGE : UI_COLOR_BG_CARD;
	uint8_t  textY  = startY + ((height - _lcdGraphics->GetCurrentFontHeight()) / 2);

	// 1. Заливаем только правую зону текста внутри карточки (x: 192 .. 304), не трогая рамку и название!
	const uint16_t clearX = startX + 184;
	const uint16_t clearW = width - 184 - 6;
	_lcdGraphics->FillRectangle(clearX, startY + 3, clearW, height - 6, cardBg);

	// 2. Пишем свежее значение прижатым к правому краю
	uint16_t prevBg = _lcdGraphics->GetBackgroundColor();
	_lcdGraphics->SetBackgroundColor(cardBg);

	uint16_t valLen = strlen(formattedValue);
	uint16_t valPx  = valLen * _lcdGraphics->GetCurrentFontWidth();
	uint16_t valX   = (startX + width - 8 > valPx) ? (startX + width - 8 - valPx) : clearX;

	_lcdGraphics->SetCursor(valX, textY);
	_lcdGraphics->WriteString((char*)formattedValue, UI_COLOR_ACCENT_GREEN);

	_lcdGraphics->SetBackgroundColor(prevBg);
}

void ButtonDrawerAnimator::DrawDtcCard(uint8_t cardIndex, uint8_t dtcNum, const char* dtcCodeStr, const char* descStr, bool isSelected) {
	const uint8_t  startY = 34 + (cardIndex * 31);
	const uint8_t  height = 27;
	const uint16_t startX = 8;
	const uint16_t width  = ST7789_WIDTH - 16; // 304px

	uint16_t cardBg      = isSelected ? UI_COLOR_BG_BADGE : UI_COLOR_BG_CARD;
	uint16_t borderColor = isSelected ? UI_COLOR_ACCENT_RED : UI_COLOR_BORDER;
	uint16_t textColor   = isSelected ? UI_COLOR_TEXT_MAIN : UI_COLOR_TEXT_MUTED;

	_lcdGraphics->FillRoundRect(startX, startY, width, height, 5, cardBg);
	_lcdGraphics->DrawRoundRect(startX, startY, width, height, 5, borderColor);

	uint16_t prevBg = _lcdGraphics->GetBackgroundColor();
	_lcdGraphics->SetBackgroundColor(cardBg);

	uint8_t textY = startY + ((height - _lcdGraphics->GetCurrentFontHeight()) / 2);

	// 1. Номер и 5-символьный код ошибки (например: #01  P0300)
	char codeBuf[16];
	snprintf(codeBuf, sizeof(codeBuf), "#%02u %s", dtcNum, dtcCodeStr);
	_lcdGraphics->SetCursor(startX + 8, textY);
	_lcdGraphics->WriteString(codeBuf, UI_COLOR_ACCENT_RED);

	// 2. Короткое описание системы/ошибки справа
	char shortDesc[24];
	snprintf(shortDesc, sizeof(shortDesc), "%.21s", descStr);
	_lcdGraphics->SetCursor(startX + 104, textY);
	_lcdGraphics->WriteString(shortDesc, textColor);

	if (isSelected) {
		_lcdGraphics->SetCursor(startX + width - 14, textY);
		_lcdGraphics->WriteChar('>', UI_COLOR_ACCENT_RED);
	}

	_lcdGraphics->SetBackgroundColor(prevBg);
}

void ButtonDrawerAnimator::DrawDtcAddModal(const char* dtcPreviewStr, const char* hintStr) {
	const uint16_t mx = 16;
	const uint8_t  my = 22;
	const uint16_t mw = 288;
	const uint8_t  mh = 196;
	const uint8_t  r  = 7;

	_lcdGraphics->FillRoundRect(mx, my, mw, mh, r, UI_COLOR_BG_PANEL);
	_lcdGraphics->FillRoundRect(mx + 1, my + 1, mw - 2, 24, r - 1, UI_COLOR_BG_APP);
	_lcdGraphics->FillRectangle(mx + 1, my + 18, mw - 2, 7, UI_COLOR_BG_APP);
	_lcdGraphics->DrawHorizontalLine(mx + 1, mx + mw - 2, my + 25, UI_COLOR_BORDER);

	uint16_t prevBg = _lcdGraphics->GetBackgroundColor();

	_lcdGraphics->SetBackgroundColor(UI_COLOR_BG_APP);
	_lcdGraphics->SetCursor(mx + 10, my + 5);
	_lcdGraphics->WriteString((char*)"ADD DTC FAULT CODE", UI_COLOR_ACCENT_RED);

	// Подсказка по типу системы (Powertrain / Chassis / Body / Network)
	_lcdGraphics->SetBackgroundColor(UI_COLOR_BG_PANEL);
	_lcdGraphics->SetCursor(mx + 14, my + 34);
	_lcdGraphics->WriteString((char*)hintStr, UI_COLOR_TEXT_MUTED);

	// Поле ввода 5-значного кода (например: P 0 3 0 _)
	const uint16_t boxX = mx + 14;
	const uint8_t  boxY = my + 56;
	const uint16_t boxW = mw - 28;
	const uint8_t  boxH = 34;

	_lcdGraphics->FillRoundRect(boxX, boxY, boxW, boxH, 5, UI_COLOR_BG_APP);
	_lcdGraphics->DrawRoundRect(boxX, boxY, boxW, boxH, 5, UI_COLOR_ACCENT_RED);

	_lcdGraphics->SetBackgroundColor(UI_COLOR_BG_APP);
	_lcdGraphics->SetCursor(boxX + 16, boxY + 9);
	_lcdGraphics->WriteString((char*)dtcPreviewStr, UI_COLOR_ACCENT_GREEN);

	// Подсказки клавиш
	_lcdGraphics->SetBackgroundColor(UI_COLOR_BG_PANEL);
	_lcdGraphics->SetCursor(mx + 14, my + 100);
	_lcdGraphics->WriteString((char*)"[*] Sys P/C/B/U  [0-9,A-D] Hex", UI_COLOR_TEXT_MAIN);
	_lcdGraphics->SetCursor(mx + 14, my + 120);
	_lcdGraphics->WriteString((char*)"[5] Save DTC     [#] Cancel", UI_COLOR_TEXT_MUTED);

	// Подвал модалки
	const uint8_t footerY = my + 152;
	_lcdGraphics->DrawHorizontalLine(mx + 1, mx + mw - 2, footerY, UI_COLOR_BORDER);

	lcdButton okBtn     = { mx + 12,  mx + 138, footerY + 7, my + mh - 8, UI_COLOR_ACCENT_GREEN, UI_COLOR_ACCENT_GREEN, (char*)"[5] ADD DTC" };
	lcdButton cancelBtn = { mx + 150, mx + 275, footerY + 7, my + mh - 8, UI_COLOR_ACCENT_RED,   UI_COLOR_ACCENT_RED,   (char*)"[#] CANCEL" };

	_lcdGraphics->SetBackgroundColor(prevBg);
	_lcdGraphics->DrawRoundRect(mx, my, mw, mh, r, UI_COLOR_BORDER);

	DrawButton(okBtn, UI_COLOR_BG_PANEL);
	DrawButton(cancelBtn, UI_COLOR_BG_PANEL);
}