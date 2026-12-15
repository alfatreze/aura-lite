#include "common.h"
#include <algorithm>
#include <string.h>
#include <nds/arm9/cache.h>
#include "core/mini-printf.h"
#include "core/math/ColorConverter.h"
#include "core/math/RgbMixer.h"
#include "themes/material/MaterialColorScheme.h"
#include "MiniCalendarRenderer.h"

namespace
{
    constexpr u8 TINY_FONT[38][3] =
    {
        {0x1F,0x11,0x1F}, {0x02,0x1F,0x00}, {0x1D,0x15,0x17}, {0x11,0x15,0x1F}, {0x07,0x04,0x1F},
        {0x17,0x15,0x1D}, {0x1F,0x15,0x1D}, {0x01,0x1D,0x03}, {0x1F,0x15,0x1F}, {0x17,0x15,0x1F},
        {0x1E,0x05,0x1E}, {0x1F,0x15,0x0A}, {0x0E,0x11,0x11}, {0x1F,0x11,0x0E}, {0x1F,0x15,0x11},
        {0x1F,0x05,0x01}, {0x0E,0x11,0x1D}, {0x1F,0x04,0x1F}, {0x11,0x1F,0x11}, {0x08,0x10,0x0F},
        {0x1F,0x04,0x1B}, {0x1F,0x10,0x10}, {0x1F,0x06,0x1F}, {0x1F,0x0E,0x1F}, {0x0E,0x11,0x0E},
        {0x1F,0x05,0x02}, {0x0E,0x19,0x1E}, {0x1F,0x0D,0x16}, {0x12,0x15,0x09}, {0x01,0x1F,0x01},
        {0x0F,0x10,0x0F}, {0x07,0x18,0x07}, {0x1F,0x0C,0x1F}, {0x1B,0x04,0x1B}, {0x03,0x1C,0x03},
        {0x19,0x15,0x13}, {0x00,0x00,0x00}, {0x18,0x04,0x03}
    };

    int tinyGlyphIndex(char ch)
    {
        if (ch >= '0' && ch <= '9') return ch - '0';
        if (ch >= 'A' && ch <= 'Z') return 10 + (ch - 'A');
        if (ch >= 'a' && ch <= 'z') return 10 + (ch - 'a');
        if (ch == '/') return 37;
        return 36;
    }

    inline void calPutPixel(u8* buf, int x, int y, u8 colorIdx)
    {
        if (x < 0 || x >= MiniCalendarRenderer::WIDTH || y < 0 || y >= MiniCalendarRenderer::HEIGHT)
            return;
        // Sub BG3 uses vertical flip (REG_BG3PD_SUB = -0x100), so row 0 lives at the bottom
        buf[(MiniCalendarRenderer::HEIGHT - 1 - y) * MiniCalendarRenderer::STRIDE + x] = colorIdx;
    }

    void calFillRect(u8* buf, int x, int y, int w, int h, u8 colorIdx)
    {
        for (int py = y; py < y + h; ++py)
            for (int px = x; px < x + w; ++px)
                calPutPixel(buf, px, py, colorIdx);
    }

    void calDrawText(u8* buf, int x, int y, const char* text, u8 colorIdx)
    {
        for (int i = 0; text[i] != 0; ++i)
        {
            const u8* glyph = TINY_FONT[tinyGlyphIndex(text[i])];
            for (int col = 0; col < 3; ++col)
            {
                u8 bits = glyph[col];
                for (int row = 0; row < 5; ++row)
                {
                    if (bits & (1u << row))
                        calPutPixel(buf, x + i * 4 + col, y + row, colorIdx);
                }
            }
        }
    }

    int dayOfWeek(int year, int month, int day)
    {
        static constexpr int t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
        int y = year;
        if (month < 3)
            y -= 1;
        return (y + y / 4 - y / 100 + y / 400 + t[month - 1] + day) % 7;
    }

    int daysInMonth(int year, int month)
    {
        static constexpr u8 days[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
        if (month == 2)
        {
            bool leap = (year % 4 == 0) && ((year % 100 != 0) || (year % 400 == 0));
            return leap ? 29 : 28;
        }
        return days[month - 1];
    }

    constexpr const char* MONTH_NAMES[12] =
    {
        "JAN", "FEB", "MAR", "APR", "MAY", "JUN",
        "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"
    };
}

void MiniCalendarRenderer::Render(const rtc_datetime_t& dateTime, const MaterialColorScheme& colorScheme,
    u8* outBitmap128x96, u16* outPalette256)
{
    memset(outBitmap128x96, 0, STRIDE * HEIGHT);

    // 2px rounded card with subtle hairline frame and header band
    calFillRect(outBitmap128x96, 1, 2, WIDTH - 2, HEIGHT - 4, 1);
    calFillRect(outBitmap128x96, 2, 1, WIDTH - 4, HEIGHT - 2, 1);
    calFillRect(outBitmap128x96, 3, 0, WIDTH - 6, 1, 7);
    calFillRect(outBitmap128x96, 3, HEIGHT - 1, WIDTH - 6, 1, 7);
    calFillRect(outBitmap128x96, 0, 3, 1, HEIGHT - 6, 7);
    calFillRect(outBitmap128x96, WIDTH - 1, 3, 1, HEIGHT - 6, 7);
    calPutPixel(outBitmap128x96, 1, 1, 7);
    calPutPixel(outBitmap128x96, WIDTH - 2, 1, 7);
    calPutPixel(outBitmap128x96, 1, HEIGHT - 2, 7);
    calPutPixel(outBitmap128x96, WIDTH - 2, HEIGHT - 2, 7);

    // Header band
    calFillRect(outBitmap128x96, 1, 2, WIDTH - 2, 13, 2);
    calFillRect(outBitmap128x96, 2, 1, WIDTH - 4, 1, 2);

    int year = 2000 + static_cast<int>(dateTime.date.year);
    int month = std::clamp<int>(dateTime.date.month, 1, 12);
    int today = std::clamp<int>(dateTime.date.monthDay, 1, 31);

    char hdrBuf[16];
    mini_snprintf(hdrBuf, sizeof(hdrBuf), "%s %d", MONTH_NAMES[month - 1], year);
    calDrawText(outBitmap128x96, 10, 6, hdrBuf, 3);

    static constexpr char WEEKDAYS[7] = { 'S', 'M', 'T', 'W', 'T', 'F', 'S' };
    for (int w = 0; w < 7; ++w)
    {
        char wk[2] = { WEEKDAYS[w], 0 };
        calDrawText(outBitmap128x96, 8 + w * 14, 19, wk, (w == 0 || w == 6) ? 5 : 4);
    }
    calFillRect(outBitmap128x96, 6, 26, WIDTH - 12, 1, 7);

    int firstDow = dayOfWeek(year, month, 1);
    int numDays = daysInMonth(year, month);
    for (int d = 1; d <= numDays; ++d)
    {
        int slot = firstDow + (d - 1);
        int col = slot % 7;
        int row = slot / 7;
        if (row >= 6)
            break;

        int cellX = 5 + col * 14;
        int cellY = 29 + row * 11;
        bool isToday = (d == today);
        if (isToday)
        {
            calFillRect(outBitmap128x96, cellX + 1, cellY, 10, 9, 5);
            calFillRect(outBitmap128x96, cellX, cellY + 1, 12, 7, 5);
        }

        char dayStr[4];
        mini_snprintf(dayStr, sizeof(dayStr), "%2d", d);
        u8 textColor = isToday ? 6 : ((col == 0 || col == 6) ? 4 : 3);
        calDrawText(outBitmap128x96, cellX + 2, cellY + 2, dayStr, textColor);
    }

    memset(outPalette256, 0, sizeof(u16) * 256);
    outPalette256[0] = ColorConverter::ToXBGR555(Rgb<5, 5, 5>(colorScheme.inverseOnSurface));
    outPalette256[1] = ColorConverter::ToXBGR555(Rgb<5, 5, 5>(
        RgbMixer::Lerp(colorScheme.inverseOnSurface, colorScheme.secondaryContainer, 55, 100)));
    outPalette256[2] = ColorConverter::ToXBGR555(Rgb<5, 5, 5>(
        RgbMixer::Lerp(colorScheme.secondaryContainer, colorScheme.primary, 28, 100)));
    outPalette256[3] = ColorConverter::ToXBGR555(Rgb<5, 5, 5>(colorScheme.onSurface));
    outPalette256[4] = ColorConverter::ToXBGR555(Rgb<5, 5, 5>(colorScheme.onSurfaceVariant));
    outPalette256[5] = ColorConverter::ToXBGR555(Rgb<5, 5, 5>(colorScheme.primary));
    outPalette256[6] = ColorConverter::ToXBGR555(Rgb<5, 5, 5>(colorScheme.onPrimary));
    outPalette256[7] = ColorConverter::ToXBGR555(Rgb<5, 5, 5>(colorScheme.outline));

    DC_FlushRange(outBitmap128x96, STRIDE * HEIGHT);
    DC_FlushRange(outPalette256, sizeof(u16) * 256);
}
