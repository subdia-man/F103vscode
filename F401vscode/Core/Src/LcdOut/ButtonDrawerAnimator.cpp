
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

void ButtonDrawerAnimator::DrawButton(lcdButton button, uint16_t bgColor) {
	FillArea(button.startx, button.finishx, button.starty, button.finishy, bgColor);
	_lcdGraphics->DrawRectangle(button.startx, button.finishx, button.starty, button.finishy, button.color);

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
	const uint8_t headerHeight = 24;
	const uint8_t footerTopY = modal.buttonLeft.starty - 8;

	// 1. Основной фон модального окна и внешняя рамка
	FillArea(modal.borderStartx, modal.borderEndx, modal.borderStarty, modal.borderFinishy, UI_COLOR_BG_PANEL);
	_lcdGraphics->DrawRectangle(modal.borderStartx, modal.borderEndx, modal.borderStarty, 
								modal.borderFinishy, UI_COLOR_BORDER);

	// 2. Шапка модалки с красным акцентом удаления (как в ECU Emulator Studio)
	FillArea(modal.borderStartx + 1, modal.borderEndx - 1, modal.borderStarty + 1, 
			 modal.borderStarty + headerHeight, UI_COLOR_BG_APP);
	_lcdGraphics->DrawHorizontalLine(modal.borderStartx + 1, modal.borderEndx - 1, 
									 modal.borderStarty + headerHeight, UI_COLOR_BORDER);

	uint16_t prevBg = _lcdGraphics->GetBackgroundColor();

	_lcdGraphics->SetBackgroundColor(UI_COLOR_BG_APP);
	_lcdGraphics->SetCursor(modal.borderStartx + 10, modal.borderStarty + 4);
	_lcdGraphics->WriteString((char*)"DELETE CONFIG", UI_COLOR_ACCENT_RED);

	// 3. Основной текст вопроса по центру тела модалки
	_lcdGraphics->SetBackgroundColor(UI_COLOR_BG_PANEL);
	uint16_t textWidth = strlen(modal.text) * _lcdGraphics->GetCurrentFontWidth();
	uint16_t textX = modal.borderStartx + ((modal.borderEndx - modal.borderStartx - textWidth) / 2);
	uint8_t bodyTop = modal.borderStarty + headerHeight;
	uint8_t textY = bodyTop + ((footerTopY - bodyTop - _lcdGraphics->GetCurrentFontHeight()) / 2);

	_lcdGraphics->SetCursor(textX, textY);
	_lcdGraphics->WriteString(modal.text, UI_COLOR_TEXT_MAIN);

	// 4. Подвал модального окна с кнопками Confirm и Cancel
	_lcdGraphics->DrawHorizontalLine(modal.borderStartx + 1, modal.borderEndx - 1, 
									 footerTopY, UI_COLOR_BORDER);
	FillArea(modal.borderStartx + 1, modal.borderEndx - 1, footerTopY + 1, 
			 modal.borderFinishy - 1, UI_COLOR_BG_APP);

	_lcdGraphics->SetBackgroundColor(prevBg);

	DrawButton(modal.buttonLeft, UI_COLOR_BG_APP);
	DrawButton(modal.buttonRight, UI_COLOR_BG_APP);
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
	FillArea(status.startx, status.finishx, status.starty, status.finishy, UI_COLOR_BG_PANEL);
	_lcdGraphics->DrawRectangle(status.startx, status.finishx, status.starty, status.finishy, status.color);
	_lcdGraphics->SetCursor(status.startx + _lcdGraphics->GetCurrentFontWidth(), status.starty);
	if (dataSource == RadioConnectionDataSource::NotConnected) {
		_lcdGraphics->WriteString(status.constText, status.warningColor);
  		return;
  	}
  	if (dataSource == RadioConnectionDataSource::CAN) {
  		status.varText = "CAN";
  	} else if (dataSource == RadioConnectionDataSource::Kline) {
  		status.varText = "K-Line";
  	} else if (dataSource == RadioConnectionDataSource::Bluetooth) {
  		status.varText = "Bluetooth";
  	}
  	char out[32];
    snprintf(out, sizeof(out), "%s%s", status.constText, status.varText);
    _lcdGraphics->WriteString(out, status.color);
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
