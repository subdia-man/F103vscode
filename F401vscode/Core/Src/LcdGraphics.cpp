/*
 * LcdGraphics.c
 *
 *  Created on: Sep 18, 2026
 *      Author: subdia
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "LcdGraphics.h"

void LcdGraphics::WriteChar(char ch, uint16_t color) {
    return _lcdDriver.DrawChar(ST7789v.CurrentX, ST7789v.CurrentY, ch, color, _currentBGColor);
}

void LcdGraphics::WriteString(char* str, uint16_t color) {
    return _lcdDriver.DrawString(ST7789v.CurrentX, ST7789v.CurrentY, str, color, _currentBGColor);
}

void LcdGraphics::DrawLine(uint16_t startx, uint16_t endx, uint16_t starty, uint16_t endy, uint16_t color) {
    _lcdDriver.DrawLine(startx, starty, endx, endy, color);
}

void LcdGraphics::DrawHorizontalLine(uint16_t startx, uint16_t endx, uint16_t y, uint16_t color) {
    if (endx < startx) std::swap(startx, endx);
    _lcdDriver.FillRect(startx, y, endx - startx + 1, 1, color);
}

void LcdGraphics::DrawVerticalLine(uint16_t x, uint16_t starty, uint16_t endy, uint16_t color) {
    if (endy < starty) std::swap(starty, endy);
    _lcdDriver.FillRect(x, starty, 1, endy - starty + 1, color);
}

void LcdGraphics::DrawRoundRect(uint16_t x0, uint16_t y0, uint16_t w, uint16_t h, uint8_t r, uint16_t color) {
    if (w < 2 * r) r = w / 2;
    if (h < 2 * r) r = h / 2;

    DrawHorizontalLine(x0 + r, x0 + w - r - 1, y0, color);
    DrawHorizontalLine(x0 + r, x0 + w - r - 1, y0 + h - 1, color);
    DrawVerticalLine(x0, y0 + r, y0 + h - r - 1, color);
    DrawVerticalLine(x0 + w - 1, y0 + r, y0 + h - r - 1, color);

    int16_t f = 1 - r;
    int16_t ddF_x = 1;
    int16_t ddF_y = -2 * r;
    int16_t x = 0;
    int16_t y = r;

    uint16_t xLeft = x0 + r;
    uint16_t xRight = x0 + w - r - 1;
    uint16_t yTop = y0 + r;
    uint16_t yBottom = y0 + h - r - 1;

    while (x <= y) {
        _lcdDriver.DrawPixel(xRight + x, yTop - y, color);
        _lcdDriver.DrawPixel(xRight + y, yTop - x, color);
        _lcdDriver.DrawPixel(xRight + x, yBottom + y, color);
        _lcdDriver.DrawPixel(xRight + y, yBottom + x, color);
        _lcdDriver.DrawPixel(xLeft - x, yBottom + y, color);
        _lcdDriver.DrawPixel(xLeft - y, yBottom + x, color);
        _lcdDriver.DrawPixel(xLeft - x, yTop - y, color);
        _lcdDriver.DrawPixel(xLeft - y, yTop - x, color);

        if (f >= 0) {
            y--;
            ddF_y += 2;
            f += ddF_y;
        }
        x++;
        ddF_x += 2;
        f += ddF_x;
    }
}

void LcdGraphics::FillRoundRect(uint16_t x0, uint16_t y0, uint16_t w, uint16_t h, uint8_t r, uint16_t color) {
    if (w < 2 * r) r = w / 2;
    if (h < 2 * r) r = h / 2;

    FillRectangle(x0 + r, y0, w - 2 * r, h, color);

    int16_t f = 1 - r;
    int16_t ddF_x = 1;
    int16_t ddF_y = -2 * r;
    int16_t x = 0;
    int16_t y = r;

    uint16_t xLeft = x0 + r;
    uint16_t xRight = x0 + w - r - 1;
    uint16_t yTop = y0 + r;
    uint16_t yBottom = y0 + h - r - 1;

    while (x <= y) {
        DrawVerticalLine(xRight + x, yTop - y, yBottom + y, color);
        DrawVerticalLine(xRight + y, yTop - x, yBottom + x, color);
        DrawVerticalLine(xLeft - x, yTop - y, yBottom + y, color);
        DrawVerticalLine(xLeft - y, yTop - x, yBottom + x, color);

        if (f >= 0) {
            y--;
            ddF_y += 2;
            f += ddF_y;
        }
        x++;
        ddF_x += 2;
        f += ddF_x;
    }
}

void LcdGraphics::DrawRectangle(uint16_t startx, uint16_t endx, uint16_t starty, uint16_t endy, uint16_t color) {
    DrawHorizontalLine(startx, endx, starty, color);
    DrawHorizontalLine(startx, endx, endy, color);
    DrawVerticalLine(startx, starty, endy, color);
    DrawVerticalLine(endx, starty, endy, color);
}

void LcdGraphics::FillRectangle(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color) {
    _lcdDriver.FillRect(x, y, w, h, color);
}

void LcdGraphics::ClearScreen() {
  	return _lcdDriver.FillScreen(_currentBGColor);
}

/* Service */

void LcdGraphics::SetCursor(uint16_t x, uint16_t y) {
    ST7789v.CurrentX = x;
    ST7789v.CurrentY = y;
    _lcdDriver.SetWindow(ST7789v.CurrentX, ST7789v.CurrentY, ST7789v.CurrentX, ST7789v.CurrentY);
    return;
}

void LcdGraphics::SetLine (LCD_Line line) {
	uint8_t maxLines = ST7789_HEIGHT / _font.CHAR_HEIGHT;
	if (line > maxLines) {
		return;
	} else {
		ST7789v.CurrentY = _font.CHAR_HEIGHT * line;
	}
	return;
}

void LcdGraphics::SetIndent(uint8_t chars) {
	uint8_t maxChars = ST7789_WIDTH / _font.CHAR_WIDTH;
	if (maxChars < chars + 1) {
		return;
	} else {
		ST7789v.CurrentX = _font.CHAR_WIDTH * chars;
	}
	return;
}

void LcdGraphics::SetTextPosition(LCD_Line line, uint8_t chars) {
	SetLine(line);
	SetIndent(chars);
	return;
}

void LcdGraphics::ClearString(LCD_Line line, uint8_t indent) {
        SetTextPosition(line, indent);
        _lcdDriver.FillRect(ST7789v.CurrentX, ST7789v.CurrentY, (ST7789_WIDTH - ST7789v.CurrentX), 
                            _font.CHAR_HEIGHT, _currentBGColor);
        SetTextPosition(line, indent);
        return;
}

uint16_t LcdGraphics::GetCurrentColor() {
    return _currentTextColor;
}

void LcdGraphics::SetCurrentColor(uint16_t color) {
    _currentTextColor = color;
    return;
}

uint16_t LcdGraphics::GetBackgroundColor() {
    return _currentBGColor;
}

void LcdGraphics::SetBackgroundColor(uint16_t color) {
    _currentBGColor = color;
    return;
}

uint16_t LcdGraphics::GetHighlightColor() {
    return _currentHighlightColor;
}

void LcdGraphics::SetHighlightColor (uint16_t color) {
    _currentHighlightColor = color;
    return;
}

uint8_t LcdGraphics::GetCurrentFontWidth() {
    return _font.CHAR_WIDTH;
}

uint8_t LcdGraphics::GetCurrentFontHeight() {
    return _font.CHAR_HEIGHT;
}

uint16_t LcdGraphics::GetCurrentX() {
    return ST7789v.CurrentX;
}

uint16_t LcdGraphics::GetCurrentY() {
    return ST7789v.CurrentY;
}
