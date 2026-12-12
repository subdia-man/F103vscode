/*
 * lcd_graphics.h
 *
 *  Created on: Sep 18, 2026
 *      Author: subdia
 */
#include <cstdint>
#include <cstddef>
#include "ST7789vLcdDriver.hpp"

#ifndef INC_LCD_GRAPHICS_H_
#define INC_LCD_GRAPHICS_H_
// В LcdGraphics.h (или отдельным блоком констант темы Studio):
#define UI_COLOR_BG_APP         0x0882  // #0F1117 — глубокий графитовый фон
#define UI_COLOR_BG_PANEL       0x10E4  // #161B26 — шапка и панели
#define UI_COLOR_BG_BADGE       0x1124  // #131926 — заливка активной строки / бейджа
#define UI_COLOR_BORDER         0x29A8  // #2A3346 — мягкие разделители и рамки
#define UI_COLOR_TEXT_MAIN      0xE77E  // #E6EDF3 — основной светлый текст
#define UI_COLOR_TEXT_MUTED     0x8CB3  // #8B949E — второстепенный текст / индексы
#define UI_COLOR_ACCENT_CYAN    0x3DEF  // #38BDF8 — фирменный неон Emulator Studio
#define UI_COLOR_ACCENT_GREEN   0x07BA  // #00F5D4 — бирюзовый индикатор ONLINE
#define UI_COLOR_ACCENT_RED     0xEA28  // #EF4444 — мягкий красный (Delete / OFFLINE)
#define UI_COLOR_BG_CARD        0x1906  // #1C2230 — фон неактивной карточки слота

typedef enum {
	First = 0x00,
	Second = 0x01,
	Third = 0x02,
	Fourth = 0x03,
	Fifth = 0x04,
	Sixth = 0x05,
	Seventh = 0x06,
	Eighth = 0x07,
	Nineth = 0x08,
	Tenth = 0x09,
	Eleventh = 0x0A,
	Twelfth = 0x0B,
	Thirteenth = 0x0C,
	Fourteenth = 0x0D,
	Fifteenth = 0x0E,
} LCD_Line;

// Struct to store transformations
typedef struct {
    uint16_t CurrentX;
    uint16_t CurrentY;
    LCD_Line line;
    uint8_t indent;
    uint8_t Initialized;
    uint8_t DisplayOn;
} LCD_t;

class LcdGraphics {
	// Screen object
	LCD_t ST7789v;
	ST7789_Font_t _font;
	ST7789_Colors_t _colors;
	uint16_t _currentTextColor = UI_COLOR_TEXT_MAIN;
	uint16_t _currentBGColor = UI_COLOR_BG_APP;
	uint16_t _currentHighlightColor = UI_COLOR_BG_BADGE;

	ST7789vLcdDriver _lcdDriver;

public:

	LcdGraphics() {}
	~LcdGraphics() {}

	void WriteChar(char ch, uint16_t color);
	void WriteString(char* str, uint16_t color);

	void DrawLine(uint16_t startx, uint16_t endx, uint16_t starty, uint16_t endy, uint16_t color);
	void DrawHorizontalLine(uint16_t startx, uint16_t endx, uint16_t y, uint16_t color);
	void DrawVerticalLine(uint16_t x, uint16_t starty, uint16_t endy, uint16_t color);
	void DrawRectangle(uint16_t startx, uint16_t endx, uint16_t starty, uint16_t endy, uint16_t color);
	void DrawRoundRect(uint16_t x0, uint16_t y0, uint16_t w, uint16_t h, uint8_t r, uint16_t color);
	void FillRoundRect(uint16_t x0, uint16_t y0, uint16_t w, uint16_t h, uint8_t r, uint16_t color);
	void FillRectangle(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);
	void ClearScreen();
	void SetTextPosition(LCD_Line line, uint8_t chars);
	void SetCursor(uint16_t x, uint16_t y);
	
	void ClearString(LCD_Line line, uint8_t indent);

	// getters and setters
	uint16_t GetCurrentColor();
	void SetCurrentColor(uint16_t color);
	uint16_t GetBackgroundColor();
	void SetBackgroundColor(uint16_t color);
	uint16_t GetHighlightColor();
	void SetHighlightColor (uint16_t color);
	uint8_t GetCurrentFontWidth();
	uint8_t GetCurrentFontHeight();
	uint16_t GetCurrentX();
	uint16_t GetCurrentY();

private:
	void SetLine (LCD_Line line);
	void SetIndent(uint8_t chars);
};
#endif /* INC_LCD_GRAPHICS_H_ */
