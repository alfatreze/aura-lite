#pragma once
#include <nds/ndstypes.h>
#include <algorithm>
#include <string.h>
#include "core/math/Rgb.h"
#include "core/math/ColorConverter.h"
#include "AuraUiFonts.h"

/// @brief Aura 2.0 RGB555 software canvas with Bayer-dithered gradients, 4x supersampled AA
///        rounded cards/circles, and baked proportional Nunito 4-bit AA typography.
class BitmapCanvas
{
public:
    static constexpr int WIDTH = 256;
    static constexpr int HEIGHT = 192;

    static constexpr u16 ToDs16(const Rgb<8, 8, 8>& c)
    {
        return static_cast<u16>(0x8000u | (c.r >> 3) | ((c.g >> 3) << 5) | ((c.b >> 3) << 10));
    }

    static constexpr u16 ToDs16(u8 r, u8 g, u8 b, bool isRgb8)
    {
        (void)isRgb8;
        return static_cast<u16>(0x8000u | (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10));
    }

    static constexpr u16 ToDs16(u8 r5, u8 g5, u8 b5)
    {
        return static_cast<u16>(0x8000u | (r5 & 31) | ((g5 & 31) << 5) | ((b5 & 31) << 10));
    }

    static inline u16 BlendRgb15(u16 dst, u16 src, u8 alpha)
    {
        if (alpha == 0) return dst;
        if (alpha >= 254) return static_cast<u16>(src | 0x8000u);

        u32 a = alpha;
        u32 inv = 255u - a;
        u32 dr = dst & 31u;
        u32 dg = (dst >> 5) & 31u;
        u32 db = (dst >> 10) & 31u;
        u32 sr = src & 31u;
        u32 sg = (src >> 5) & 31u;
        u32 sb = (src >> 10) & 31u;

        u32 rr = (dr * inv + sr * a + 127u) >> 8;
        u32 rg = (dg * inv + sg * a + 127u) >> 8;
        u32 rb = (db * inv + sb * a + 127u) >> 8;
        if (rr > 31u) rr = 31u;
        if (rg > 31u) rg = 31u;
        if (rb > 31u) rb = 31u;
        return static_cast<u16>(0x8000u | rr | (rg << 5) | (rb << 10));
    }

    static inline u16 BlendRgb15Alpha4(u16 dst, u16 src, u8 a4)
    {
        if (a4 == 0) return dst;
        if (a4 >= 15) return static_cast<u16>(src | 0x8000u);
        static constexpr u8 kMap16[16] = { 0, 17, 34, 51, 68, 85, 102, 119, 136, 153, 170, 187, 204, 221, 238, 255 };
        return BlendRgb15(dst, src, kMap16[a4]);
    }

    static inline void BlendPixel(u16* buf, int x, int y, u16 color, u8 alpha)
    {
        if (!buf || x < 0 || x >= WIDTH || y < 0 || y >= HEIGHT || alpha == 0)
            return;
        u16& cell = buf[y * WIDTH + x];
        cell = BlendRgb15(cell, color, alpha);
    }

    static void FillRect(u16* buf, int x, int y, int w, int h, u16 color)
    {
        if (!buf)
            return;
        int x0 = x < 0 ? 0 : x;
        int y0 = y < 0 ? 0 : y;
        int x1 = (x + w > WIDTH) ? WIDTH : (x + w);
        int y1 = (y + h > HEIGHT) ? HEIGHT : (y + h);
        u16 c = static_cast<u16>(color | 0x8000u);
        for (int py = y0; py < y1; ++py)
        {
            u16* row = buf + py * WIDTH;
            for (int px = x0; px < x1; ++px)
                row[px] = c;
        }
    }

    static void Clear(u16* buf, u16 color)
    {
        if (!buf)
            return;
        u32 c16 = static_cast<u16>(color | 0x8000u);
        u32 color32 = (c16 << 16) | c16;
        u32* dst = reinterpret_cast<u32*>(buf);
        for (int i = 0; i < (WIDTH * HEIGHT) / 2; ++i)
            dst[i] = color32;
    }

    static void RenderAuraBackdrop(u16* buf,
        u8 r0, u8 g0, u8 b0, u8 r1, u8 g1, u8 b1,
        int cx, int cy, int outerR, u8 accR, u8 accG, u8 accB, u8 outerAlpha,
        int innerR = 0, u8 innerAlpha = 0)
    {
        if (!buf)
            return;
        static constexpr s8 kBayer4x4[16] = {
            -3,  1, -2,  2,
             3, -1,  4,  0,
            -2,  2, -3,  1,
             4,  0,  3, -1,
        };
        int outerR2 = outerR * outerR;
        int innerR2 = innerR * innerR;
        bool hasAura = (outerR > 0 && outerAlpha > 0) || (innerR > 0 && innerAlpha > 0);

        for (int y = 0; y < HEIGHT; ++y)
        {
            int baseR = r0 + ((static_cast<int>(r1) - static_cast<int>(r0)) * y) / (HEIGHT - 1);
            int baseG = g0 + ((static_cast<int>(g1) - static_cast<int>(g0)) * y) / (HEIGHT - 1);
            int baseB = b0 + ((static_cast<int>(b1) - static_cast<int>(b0)) * y) / (HEIGHT - 1);
            int dy = y - cy;
            int dy2 = dy * dy;
            int bayerRow = (y & 3) << 2;
            u16* row = buf + y * WIDTH;

            for (int x = 0; x < WIDTH; ++x)
            {
                int rr = baseR;
                int gg = baseG;
                int bb = baseB;

                if (hasAura)
                {
                    int dx = x - cx;
                    int d2 = dx * dx + dy2;
                    int auraAlpha = 0;
                    if (outerR > 0 && outerAlpha > 0 && d2 < outerR2)
                    {
                        int t = ((outerR2 - d2) * 255) / outerR2;
                        int falloff = (t * t) >> 8;
                        auraAlpha += (static_cast<int>(outerAlpha) * falloff) >> 8;
                    }
                    if (innerR > 0 && innerAlpha > 0 && d2 < innerR2)
                    {
                        int t = ((innerR2 - d2) * 255) / innerR2;
                        int falloff = (t * t) >> 8;
                        auraAlpha += (static_cast<int>(innerAlpha) * falloff) >> 8;
                    }
                    if (auraAlpha > 0)
                    {
                        if (auraAlpha > 255) auraAlpha = 255;
                        int inv = 255 - auraAlpha;
                        rr = (rr * inv + static_cast<int>(accR) * auraAlpha) >> 8;
                        gg = (gg * inv + static_cast<int>(accG) * auraAlpha) >> 8;
                        bb = (bb * inv + static_cast<int>(accB) * auraAlpha) >> 8;
                    }
                }

                int d = kBayer4x4[bayerRow | (x & 3)];
                int r5 = std::clamp(rr + d, 0, 255) >> 3;
                int g5 = std::clamp(gg + d, 0, 255) >> 3;
                int b5 = std::clamp(bb + d, 0, 255) >> 3;
                row[x] = static_cast<u16>(0x8000u | r5 | (g5 << 5) | (b5 << 10));
            }
        }
    }

    static void FillRoundedRect(u16* buf, int x, int y, int w, int h, int radius, u16 color, u8 alpha = 255)
    {
        DrawRoundedBoxImpl(buf, x, y, w, h, radius, color, alpha, 0, 0);
    }

    static void DrawRoundedCard(u16* buf, int x, int y, int w, int h, int radius,
        u16 fillCol, u8 fillAlpha, u16 borderCol, u8 borderAlpha)
    {
        DrawRoundedBoxImpl(buf, x, y, w, h, radius, fillCol, fillAlpha, borderCol, borderAlpha);
    }

    static void FillCircleAlpha(u16* buf, int cx, int cy, int r, u16 color, u8 alpha)
    {
        if (!buf || r <= 0 || alpha == 0)
            return;
        int x0 = std::max(0, cx - r);
        int x1 = std::min(WIDTH - 1, cx + r);
        int y0 = std::max(0, cy - r);
        int y1 = std::min(HEIGHT - 1, cy + r);
        int rScaled = r * 4;
        int r2Scaled = rScaled * rScaled;
        for (int py = y0; py <= y1; ++py)
        {
            int sy = (py - cy) * 4;
            u16* row = buf + py * WIDTH;
            for (int px = x0; px <= x1; ++px)
            {
                int sx = (px - cx) * 4;
                int cov = 0;
                for (int oy = -1; oy <= 1; oy += 2)
                {
                    int vy = sy + oy;
                    for (int ox = -1; ox <= 1; ox += 2)
                    {
                        int vx = sx + ox;
                        if (vx * vx + vy * vy <= r2Scaled)
                            ++cov;
                    }
                }
                if (cov > 0)
                {
                    u8 a = static_cast<u8>((static_cast<int>(alpha) * cov) >> 2);
                    row[px] = BlendRgb15(row[px], color, a);
                }
            }
        }
    }

    static void DrawHorizontalDivider(u16* buf, int x, int y, int w, u16 color, u8 alpha)
    {
        if (!buf || w <= 0 || alpha == 0 || y < 0 || y >= HEIGHT)
            return;
        int x0 = std::max(0, x);
        int x1 = std::min(WIDTH, x + w);
        u16* row = buf + y * WIDTH;
        for (int px = x0; px < x1; ++px)
            row[px] = BlendRgb15(row[px], color, alpha);
    }

    static int MeasureTextAA(const UiFont& font, const char* text)
    {
        if (!text) return 0;
        int w = 0;
        const char* p = text;
        while (*p)
        {
            int idx = NextGlyphIdx(p);
            w += font.glyphs[idx].advance;
        }
        return w;
    }

    static int MeasureTextSpanAA(const UiFont& font, const char* text, int count)
    {
        if (!text || count <= 0) return 0;
        int w = 0;
        const char* p = text;
        const char* end = text + count;
        while (p < end && *p)
        {
            int idx = NextGlyphIdx(p);
            w += font.glyphs[idx].advance;
        }
        return w;
    }

    static void MeasureTextInkBounds(const UiFont& font, const char* text, int& outLeft, int& outRight)
    {
        outLeft = 0;
        outRight = 0;
        if (!text || !text[0])
            return;
        int cursorX = 0;
        bool hasInk = false;
        const char* p = text;
        while (*p)
        {
            int idx = NextGlyphIdx(p);
            const UiGlyph& g = font.glyphs[idx];
            if (g.width > 0)
            {
                int l = cursorX + g.xOff;
                int r = l + g.width;
                if (!hasInk) { outLeft = l; outRight = r; hasInk = true; }
                else { if (l < outLeft) outLeft = l; if (r > outRight) outRight = r; }
            }
            cursorX += g.advance;
        }
        if (!hasInk)
            outRight = cursorX;
    }

    static int DrawTextVertCenteredY(const UiFont& font, int by, int bh)
    {
        const UiGlyph& cap = font.glyphs['H' - 32];
        int capTopFromY = static_cast<int>(font.ascent) + static_cast<int>(cap.yOff);
        int topY = by + (bh - static_cast<int>(cap.height)) / 2;
        return topY - capTopFromY;
    }

    static void DrawTextAA(u16* buf, const UiFont& font, int x, int y, const char* text, u16 color, int maxWidth = 0)
    {
        if (!buf || !text || !text[0])
            return;

        const int ellIdx = 96;
        int ellW = (ellIdx < font.glyphCount) ? font.glyphs[ellIdx].advance : 0;
        bool truncate = (maxWidth > 0 && MeasureTextAA(font, text) > maxWidth);
        int limit = truncate ? std::max(0, maxWidth - ellW) : 9999;

        int cursorX = x;
        int baselineY = y + font.ascent;
        const char* p = text;
        while (*p)
        {
            int idx = NextGlyphIdx(p);
            const UiGlyph& g = font.glyphs[idx];
            if (truncate && (cursorX - x + g.advance) > limit)
            {
                if (ellIdx < font.glyphCount)
                    DrawGlyphAA(buf, font, cursorX, baselineY, font.glyphs[ellIdx], color);
                break;
            }
            DrawGlyphAA(buf, font, cursorX, baselineY, g, color);
            cursorX += g.advance;
        }
    }

    static void DrawTextSpanAA(u16* buf, const UiFont& font, int x, int y, const char* text, int count, u16 color)
    {
        if (!buf || !text || count <= 0)
            return;
        int cursorX = x;
        int baselineY = y + font.ascent;
        const char* p = text;
        const char* end = text + count;
        while (p < end && *p)
        {
            char ch = *p;
            if (ch == '\t')
            {
                cursorX += font.glyphs[0].advance * 2;
                ++p;
                continue;
            }
            int idx = NextGlyphIdx(p);
            const UiGlyph& g = font.glyphs[idx];
            DrawGlyphAA(buf, font, cursorX, baselineY, g, color);
            cursorX += g.advance;
        }
    }

    static void DrawTextCenteredInBox(u16* buf, const UiFont& font, int bx, int by, int bw, int bh,
        const char* text, u16 color, int maxWidth = 0)
    {
        if (!buf || !text || !text[0])
            return;
        int drawY = DrawTextVertCenteredY(font, by, bh);
        int advW = MeasureTextAA(font, text);
        if (maxWidth > 0 && advW > maxWidth)
        {
            DrawTextAA(buf, font, bx + (bw - maxWidth) / 2, drawY, text, color, maxWidth);
            return;
        }
        int inkL = 0, inkR = 0;
        MeasureTextInkBounds(font, text, inkL, inkR);
        int inkW = inkR - inkL;
        int drawX = bx + (bw - inkW) / 2 - inkL;
        DrawTextAA(buf, font, drawX, drawY, text, color, 0);
    }

    static void DrawTextCenteredAA(u16* buf, const UiFont& font, int cx, int y, const char* text, u16 color, int maxWidth = 0)
    {
        int w = MeasureTextAA(font, text);
        if (maxWidth > 0 && w > maxWidth)
            w = maxWidth;
        DrawTextAA(buf, font, cx - (w / 2), y, text, color, maxWidth);
    }

    static void DrawTextRightAA(u16* buf, const UiFont& font, int rightX, int y, const char* text, u16 color, int maxWidth = 0)
    {
        int w = MeasureTextAA(font, text);
        if (maxWidth > 0 && w > maxWidth)
            w = maxWidth;
        DrawTextAA(buf, font, rightX - w, y, text, color, maxWidth);
    }

    // Legacy 5x7 fallbacks preserved for compatibility
    static void DrawChar(u16* buf, int x, int y, char ch, u16 color)
    {
        if (!buf || y <= -7 || y >= HEIGHT || x <= -5 || x >= WIDTH)
            return;
        unsigned char uc = static_cast<unsigned char>(ch);
        if (uc < 32 || uc > 126)
            uc = '?';
        const u8* glyph = FONT_5X7[uc - 32];
        for (int col = 0; col < 5; ++col)
        {
            int px = x + col;
            if (px < 0 || px >= WIDTH)
                continue;
            u8 bits = glyph[col];
            for (int row = 0; row < 7; ++row)
            {
                if (bits & (1u << row))
                {
                    int py = y + row;
                    if (py >= 0 && py < HEIGHT)
                        buf[py * WIDTH + px] = color;
                }
            }
        }
    }

    static void DrawText(u16* buf, int x, int y, const char* text, int maxChars, u16 color)
    {
        if (!buf || !text)
            return;
        for (int i = 0; text[i] != 0 && (maxChars < 0 || i < maxChars); ++i)
            DrawChar(buf, x + i * 6, y, text[i], color);
    }

    static void DrawTextSpan(u16* buf, int x, int y, const char* text, int count, u16 color)
    {
        if (!buf || !text)
            return;
        for (int i = 0; i < count && text[i] != 0; ++i)
            DrawChar(buf, x + i * 6, y, text[i], color);
    }

private:
    static inline int NextGlyphIdx(const char*& p)
    {
        unsigned char c = static_cast<unsigned char>(*p++);
        if (c == 0x01) return 95;
        if (c == 0x02) return 96;
        if (c == 0xC2 && static_cast<unsigned char>(p[0]) == 0xB7)
        {
            ++p;
            return 95;
        }
        if (c == 0xE2 && static_cast<unsigned char>(p[0]) == 0x80 && static_cast<unsigned char>(p[1]) == 0xA6)
        {
            p += 2;
            return 96;
        }
        if (c >= 32 && c <= 126)
            return static_cast<int>(c - 32);
        return static_cast<int>('?' - 32);
    }

    static inline void DrawGlyphAA(u16* buf, const UiFont& font, int x, int baselineY, const UiGlyph& g, u16 color)
    {
        if (g.width == 0 || g.height == 0)
            return;
        int gx = x + g.xOff;
        int gy = baselineY + g.yOff;
        const u8* bm = font.bitmap + g.dataOffset;

        for (int row = 0; row < g.height; ++row)
        {
            int py = gy + row;
            if (py < 0 || py >= HEIGHT)
                continue;
            u16* dstRow = buf + py * WIDTH;
            int rowBase = row * g.width;
            for (int col = 0; col < g.width; ++col)
            {
                int px = gx + col;
                if (px < 0 || px >= WIDTH)
                    continue;
                int pixIdx = rowBase + col;
                u8 byte = bm[pixIdx >> 1];
                u8 a4 = (pixIdx & 1) ? (byte & 0x0Fu) : (byte >> 4);
                if (a4 > 0)
                    dstRow[px] = BlendRgb15Alpha4(dstRow[px], color, a4);
            }
        }
    }

    static void DrawRoundedBoxImpl(u16* buf, int x, int y, int w, int h, int radius,
        u16 fillCol, u8 fillAlpha, u16 borderCol, u8 borderAlpha)
    {
        if (!buf || w <= 0 || h <= 0)
            return;
        if (fillAlpha == 0 && borderAlpha == 0)
            return;

        int r = std::max(0, std::min(radius, std::min(w / 2, h / 2)));
        int x0 = std::max(0, x);
        int y0 = std::max(0, y);
        int x1 = std::min(WIDTH, x + w);
        int y1 = std::min(HEIGHT, y + h);

        int rOuter4 = r * 4;
        int rOuter4Sq = rOuter4 * rOuter4;
        int rInner4 = std::max(0, r - 1) * 4;
        int rInner4Sq = rInner4 * rInner4;

        for (int py = y0; py < y1; ++py)
        {
            u16* row = buf + py * WIDTH;
            int ry = py - y;
            bool inTopBand = (ry < r);
            bool inBotBand = (ry >= h - r);
            bool inEdgeY = (ry == 0 || ry == h - 1);

            for (int px = x0; px < x1; ++px)
            {
                int rx = px - x;
                bool inLeftBand = (rx < r);
                bool inRightBand = (rx >= w - r);
                bool inCorner = (inTopBand || inBotBand) && (inLeftBand || inRightBand);

                if (!inCorner)
                {
                    bool isBorder = (borderAlpha > 0) && (inEdgeY || rx == 0 || rx == w - 1);
                    if (isBorder)
                        row[px] = BlendRgb15(row[px], borderCol, borderAlpha);
                    else if (fillAlpha > 0)
                        row[px] = BlendRgb15(row[px], fillCol, fillAlpha);
                    continue;
                }

                int cx4 = (inLeftBand ? r : (w - r)) * 4;
                int cy4 = (inTopBand ? r : (h - r)) * 4;
                int baseX4 = rx * 4 - cx4;
                int baseY4 = ry * 4 - cy4;

                int covOuter = 0;
                int covInner = 0;
                for (int oy = 1; oy <= 3; oy += 2)
                {
                    int vy = baseY4 + oy;
                    int vy2 = vy * vy;
                    for (int ox = 1; ox <= 3; ox += 2)
                    {
                        int vx = baseX4 + ox;
                        int d2 = vx * vx + vy2;
                        if (d2 <= rOuter4Sq) ++covOuter;
                        if (borderAlpha > 0 && d2 <= rInner4Sq) ++covInner;
                    }
                }

                if (covOuter == 0)
                    continue;

                if (borderAlpha == 0)
                {
                    u8 fa = static_cast<u8>((static_cast<int>(fillAlpha) * covOuter) >> 2);
                    row[px] = BlendRgb15(row[px], fillCol, fa);
                }
                else
                {
                    int covRing = std::max(0, covOuter - covInner);
                    if (covInner > 0 && fillAlpha > 0)
                    {
                        u8 fa = static_cast<u8>((static_cast<int>(fillAlpha) * covInner) >> 2);
                        row[px] = BlendRgb15(row[px], fillCol, fa);
                    }
                    if (covRing > 0)
                    {
                        u8 ba = static_cast<u8>((static_cast<int>(borderAlpha) * covRing) >> 2);
                        row[px] = BlendRgb15(row[px], borderCol, ba);
                    }
                }
            }
        }
    }

    static inline constexpr u8 FONT_5X7[95][5] =
    {
        {0x00,0x00,0x00,0x00,0x00}, {0x00,0x00,0x5F,0x00,0x00}, {0x00,0x07,0x00,0x07,0x00}, //  !"
        {0x14,0x7F,0x14,0x7F,0x14}, {0x24,0x2A,0x7F,0x2A,0x12}, {0x23,0x13,0x08,0x64,0x62}, // #$%
        {0x36,0x49,0x55,0x22,0x50}, {0x00,0x05,0x03,0x00,0x00}, {0x00,0x1C,0x22,0x41,0x00}, // &' (
        {0x00,0x41,0x22,0x1C,0x00}, {0x14,0x08,0x3E,0x08,0x14}, {0x08,0x08,0x3E,0x08,0x08}, // )*+
        {0x00,0x50,0x30,0x00,0x00}, {0x08,0x08,0x08,0x08,0x08}, {0x00,0x60,0x60,0x00,0x00}, // ,-.
        {0x20,0x10,0x08,0x04,0x02}, {0x3E,0x51,0x49,0x45,0x3E}, {0x00,0x42,0x7F,0x40,0x00}, // /01
        {0x42,0x61,0x51,0x49,0x46}, {0x21,0x41,0x45,0x4B,0x31}, {0x18,0x14,0x12,0x7F,0x10}, // 234
        {0x27,0x45,0x45,0x45,0x39}, {0x3C,0x4A,0x49,0x49,0x30}, {0x01,0x71,0x09,0x05,0x03}, // 567
        {0x36,0x49,0x49,0x49,0x36}, {0x06,0x49,0x49,0x29,0x1E}, {0x00,0x36,0x36,0x00,0x00}, // 89:
        {0x00,0x56,0x36,0x00,0x00}, {0x08,0x14,0x22,0x41,0x00}, {0x14,0x14,0x14,0x14,0x14}, // ;<=
        {0x00,0x41,0x22,0x14,0x08}, {0x02,0x01,0x51,0x09,0x06}, {0x32,0x49,0x79,0x41,0x3E}, // >?@
        {0x7E,0x11,0x11,0x11,0x7E}, {0x7F,0x49,0x49,0x49,0x36}, {0x3E,0x41,0x41,0x41,0x22}, // ABC
        {0x7F,0x41,0x41,0x22,0x1C}, {0x7F,0x49,0x49,0x49,0x41}, {0x7F,0x09,0x09,0x09,0x01}, // DEF
        {0x3E,0x41,0x49,0x49,0x7A}, {0x7F,0x08,0x08,0x08,0x7F}, {0x00,0x41,0x7F,0x41,0x00}, // GHI
        {0x20,0x40,0x41,0x3F,0x01}, {0x7F,0x08,0x14,0x22,0x41}, {0x7F,0x40,0x40,0x40,0x40}, // JKL
        {0x7F,0x02,0x0C,0x02,0x7F}, {0x7F,0x04,0x08,0x10,0x7F}, {0x3E,0x41,0x41,0x41,0x3E}, // MNO
        {0x7F,0x09,0x09,0x09,0x06}, {0x3E,0x41,0x51,0x21,0x5E}, {0x7F,0x09,0x19,0x29,0x46}, // PQR
        {0x46,0x49,0x49,0x49,0x31}, {0x01,0x01,0x7F,0x01,0x01}, {0x3F,0x40,0x40,0x40,0x3F}, // STU
        {0x1F,0x20,0x40,0x20,0x1F}, {0x3F,0x40,0x38,0x40,0x3F}, {0x63,0x14,0x08,0x14,0x63}, // VWX
        {0x07,0x08,0x70,0x08,0x07}, {0x61,0x51,0x49,0x45,0x43}, {0x00,0x7F,0x41,0x41,0x00}, // YZ[
        {0x02,0x04,0x08,0x10,0x20}, {0x00,0x41,0x41,0x7F,0x00}, {0x04,0x02,0x01,0x02,0x04}, // \]^
        {0x40,0x40,0x40,0x40,0x40}, {0x00,0x01,0x02,0x04,0x00}, {0x20,0x54,0x54,0x54,0x78}, // _`a
        {0x7F,0x48,0x44,0x44,0x38}, {0x38,0x44,0x44,0x44,0x20}, {0x38,0x44,0x44,0x48,0x7F}, // bcd
        {0x38,0x54,0x54,0x54,0x18}, {0x08,0x7E,0x09,0x01,0x02}, {0x0C,0x52,0x52,0x52,0x3E}, // efg
        {0x7F,0x08,0x04,0x04,0x78}, {0x00,0x44,0x7D,0x40,0x00}, {0x20,0x40,0x44,0x3D,0x00}, // hij
        {0x7F,0x10,0x28,0x44,0x00}, {0x00,0x41,0x7F,0x40,0x00}, {0x7C,0x04,0x18,0x04,0x78}, // klm
        {0x7C,0x08,0x04,0x04,0x78}, {0x38,0x44,0x44,0x44,0x38}, {0x7C,0x14,0x14,0x14,0x08}, // nop
        {0x08,0x14,0x14,0x18,0x7C}, {0x7C,0x08,0x04,0x04,0x08}, {0x48,0x54,0x54,0x54,0x20}, // qrs
        {0x04,0x3F,0x44,0x40,0x20}, {0x3C,0x40,0x40,0x20,0x7C}, {0x1C,0x20,0x40,0x20,0x1C}, // tuv
        {0x3C,0x40,0x30,0x40,0x3C}, {0x44,0x28,0x10,0x28,0x44}, {0x0C,0x50,0x50,0x50,0x3C}, // wxy
        {0x44,0x64,0x54,0x4C,0x44}, {0x00,0x08,0x36,0x41,0x00}, {0x00,0x00,0x7F,0x00,0x00}, // z{|
        {0x00,0x41,0x36,0x08,0x00}, {0x10,0x08,0x08,0x10,0x08}                             // }~
    };
};
