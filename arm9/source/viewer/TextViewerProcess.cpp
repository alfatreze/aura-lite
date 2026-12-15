#include "common.h"
#include <algorithm>
#include <string.h>
#include <nds/arm9/cache.h>
#include "core/mini-printf.h"
#include "core/StringUtil.h"
#include "fat/File.h"
#include "bgm/UiSoundService.h"
#include "services/process/ProcessManager.h"
#include "App.h"
#include "BitmapCanvas.h"
#include "DualScreenBitmapDisplay.h"
#include "ViewerRequest.h"
#include "TextViewerProcess.h"

namespace
{
    constexpr u32 MAX_TEXT_BYTES = 384 * 1024;
    constexpr int MAX_TEXT_W = 230;
    constexpr int LINE_HEIGHT = 13;
    constexpr int MARGIN_X = 12;
    constexpr int TOP_HEADER_H = 22;
    constexpr int TOP_BODY_H = 156;     // Exact 12 * 13 lines (y = 22..178), leaving 14px bottom hinge margin
    constexpr int BOT_BODY_Y = 8;       // 8px top hinge margin on bottom screen
    constexpr int BOT_BODY_H = 156;     // Exact 12 * 13 lines (y = 8..164)
    constexpr int BOT_FOOTER_H = 22;    // y = 170..191
    constexpr int TOTAL_DUAL_BODY_H = TOP_BODY_H + BOT_BODY_H; // 312px = 24 exact lines

    struct ReaderPalette
    {
        u8 r0, g0, b0;
        u8 r1, g1, b1;
        u8 accR, accG, accB;
        u8 auraAlpha;
        u16 fg;
        u16 barBg;
        u16 barFg;
        u16 border;
        u16 accent;
        u16 onAccent;
        u16 muted;
    };

    constexpr ReaderPalette READER_THEMES[3] =
    {
        // 0: Twilight
        {
            20, 14, 34, 30, 20, 48, 255, 141, 184, 36,
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(246, 239, 249)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(32, 23, 48)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(252, 244, 252)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(86, 66, 112)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(255, 141, 184)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(22, 12, 30)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(170, 150, 190))
        },
        // 1: Warm Paper
        {
            247, 238, 222, 238, 226, 204, 198, 120, 82, 28,
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(48, 34, 22)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(232, 218, 194)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(42, 28, 18)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(188, 168, 138)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(184, 86, 56)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(255, 250, 245)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(132, 110, 88))
        },
        // 2: Daylight
        {
            253, 247, 252, 244, 233, 246, 228, 108, 158, 32,
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(32, 22, 38)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(244, 230, 240)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(36, 22, 34)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(202, 174, 204)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(196, 52, 110)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(255, 252, 255)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(120, 98, 122))
        }
    };
}

TextViewerProcess::TextViewerProcess()
    : _inputProvider(&_keyInputSource, &_touchInputSource)
    , _inputRepeater(&_inputProvider,
        InputKey::DpadUp | InputKey::DpadDown | InputKey::DpadLeft | InputKey::DpadRight | InputKey::L | InputKey::R,
        18, 4) { }

void TextViewerProcess::LoadTextFile(const char* path)
{
    _textLength = 0;
    _lines.clear();

    auto file = std::make_unique<File>();
    if (!path || path[0] == 0 || file->Open(path, FA_READ | FA_OPEN_EXISTING) != FR_OK)
    {
        static constexpr char kErr[] = "Unable to open text file.";
        _textLength = sizeof(kErr) - 1;
        _textData = std::make_unique_for_overwrite<char[]>(_textLength + 1);
        memcpy(_textData.get(), kErr, _textLength + 1);
        BuildWrappedLines();
        return;
    }

    u32 size = std::min<u32>(file->GetSize(), MAX_TEXT_BYTES);
    _textData = std::make_unique_for_overwrite<char[]>(size + 1);
    u32 bytesRead = 0;
    if (size > 0 && file->Read(_textData.get(), size, bytesRead) == FR_OK)
    {
        // Normalize common UTF-8 punctuation to clean ASCII in-place so walkthroughs/manuals read crisply
        u32 out = 0;
        u32 in = 0;
        u8* p = reinterpret_cast<u8*>(_textData.get());
        while (in < bytesRead)
        {
            u8 b0 = p[in];
            if (b0 == 0xC2 && in + 1 < bytesRead)
            {
                u8 b1 = p[in + 1];
                if (b1 == 0xA0) { p[out++] = ' '; in += 2; continue; }
                if (b1 == 0xB7) { p[out++] = '*'; in += 2; continue; }
            }
            if (b0 == 0xE2 && in + 2 < bytesRead)
            {
                u8 b1 = p[in + 1];
                u8 b2 = p[in + 2];
                if (b1 == 0x80)
                {
                    if (b2 == 0x98 || b2 == 0x99) { p[out++] = '\''; in += 3; continue; }
                    if (b2 == 0x9C || b2 == 0x9D) { p[out++] = '"'; in += 3; continue; }
                    if (b2 == 0x93 || b2 == 0x94) { p[out++] = '-'; in += 3; continue; }
                    if (b2 == 0xA2) { p[out++] = '*'; in += 3; continue; }
                    if (b2 == 0xA6 && out + 3 <= bytesRead)
                    {
                        p[out++] = '.';
                        if (out < in + 1) p[out++] = '.';
                        if (out < in + 2) p[out++] = '.';
                        in += 3;
                        continue;
                    }
                }
            }
            p[out++] = static_cast<char>(b0);
            in++;
        }
        _textLength = out;
    }
    _textData[_textLength] = 0;
    file->Close();
    BuildWrappedLines();
}

void TextViewerProcess::BuildWrappedLines()
{
    _lines.reserve(std::max<u32>(64, _textLength / 28));
    const char* data = _textData.get();
    u32 i = 0;

    while (i < _textLength)
    {
        if (data[i] == '\r')
        {
            i++;
            if (i < _textLength && data[i] == '\n')
                i++;
            _lines.push_back({ i, 0 });
            continue;
        }
        if (data[i] == '\n')
        {
            _lines.push_back({ i, 0 });
            i++;
            continue;
        }

        u32 lineStart = i;
        u32 lastSpace = 0;
        bool hasSpace = false;
        int lineW = 0;
        while (i < _textLength && data[i] != '\n' && data[i] != '\r')
        {
            unsigned char uc = static_cast<unsigned char>(data[i]);
            int adv = 0;
            if (uc == '\t')
            {
                adv = kFontCaption.glyphs[0].advance * 2;
            }
            else
            {
                int idx = (uc < 32 || uc > 126) ? ('?' - 32) : (uc - 32);
                adv = kFontCaption.glyphs[idx].advance;
            }
            if (lineW > 0 && lineW + adv > MAX_TEXT_W)
                break;
            if (data[i] == ' ')
            {
                lastSpace = i;
                hasSpace = true;
            }
            lineW += adv;
            i++;
        }

        if (i < _textLength && data[i] != '\n' && data[i] != '\r' && hasSpace && lastSpace > lineStart)
        {
            u32 wrapLen = lastSpace - lineStart;
            _lines.push_back({ lineStart, static_cast<u16>(wrapLen) });
            i = lastSpace + 1;
        }
        else
        {
            _lines.push_back({ lineStart, static_cast<u16>(i - lineStart) });
            if (i < _textLength && (data[i] == '\n' || data[i] == '\r'))
            {
                if (data[i] == '\r') i++;
                if (i < _textLength && data[i] == '\n') i++;
            }
        }
    }

    if (_lines.empty())
    {
        _lines.push_back({ 0, 0 });
    }
}

int TextViewerProcess::GetMaxScrollPx() const
{
    int contentH = static_cast<int>(_lines.size()) * LINE_HEIGHT;
    return std::max(0, contentH - TOTAL_DUAL_BODY_H);
}

void TextViewerProcess::DrawScreenLines(u16* buf, int bodyTopY, int bodyH, int firstPixelY, u16 bgColor, u16 fgColor) const
{
    (void)bgColor;
    int startLine = std::max(0, firstPixelY / LINE_HEIGHT);
    int endLine = std::min<int>(_lines.size() - 1, (firstPixelY + bodyH + LINE_HEIGHT - 1) / LINE_HEIGHT);
    const char* text = _textData.get();

    for (int idx = startLine; idx <= endLine; ++idx)
    {
        int drawY = bodyTopY + (idx * LINE_HEIGHT - firstPixelY);
        // Hinge-safe guard: never clip half a line across top bar, DS hinge, or bottom HUD
        if (drawY < bodyTopY - 1 || drawY + LINE_HEIGHT > bodyTopY + bodyH + 1)
            continue;
        const auto& span = _lines[idx];
        if (span.length > 0)
            BitmapCanvas::DrawTextSpanAA(buf, kFontCaption, MARGIN_X, drawY, text + span.offset, span.length, fgColor);
    }
}

void TextViewerProcess::RenderFrame()
{
    const auto& pal = READER_THEMES[_readerTheme % 3];
    int scrollY = std::clamp(_scroller.GetValue(), 0, GetMaxScrollPx());

    BitmapCanvas::RenderAuraBackdrop(_topBackBuf.get(),
        pal.r0, pal.g0, pal.b0, pal.r1, pal.g1, pal.b1,
        128, 96, 110, pal.accR, pal.accG, pal.accB, pal.auraAlpha, 44, 18);
    BitmapCanvas::RenderAuraBackdrop(_bottomBackBuf.get(),
        pal.r0, pal.g0, pal.b0, pal.r1, pal.g1, pal.b1,
        128, 96, 110, pal.accR, pal.accG, pal.accB, pal.auraAlpha / 2, 0, 0);

    // Body lines split cleanly across Top and Bottom screens with hinge clearance
    DrawScreenLines(_topBackBuf.get(), TOP_HEADER_H, TOP_BODY_H, scrollY, pal.barBg, pal.fg);
    DrawScreenLines(_bottomBackBuf.get(), BOT_BODY_Y, BOT_BODY_H, scrollY + TOP_BODY_H, pal.barBg, pal.fg);

    // Top Aura glass header bar
    BitmapCanvas::FillRect(_topBackBuf.get(), 0, 0, 256, TOP_HEADER_H - 1, pal.barBg);
    BitmapCanvas::DrawHorizontalDivider(_topBackBuf.get(), 0, TOP_HEADER_H - 1, 256, pal.accent, 140);

    const char* path = ViewerRequest::GetTargetPath();
    const char* slash = strrchr(path, '/');
    const char* fileName = (slash && slash[1] != 0) ? slash + 1 : path;
    BitmapCanvas::DrawTextAA(_topBackBuf.get(), kFontBody, 8, 3, fileName, pal.barFg, 152);

    int maxScroll = GetMaxScrollPx();
    int pct = maxScroll > 0 ? (scrollY * 100) / maxScroll : 100;
    int topLine = std::min<int>(_lines.size(), (scrollY / LINE_HEIGHT) + 1);
    char infoBuf[24];
    mini_snprintf(infoBuf, sizeof(infoBuf), "L%d/%u  \x01  %d%%", topLine, static_cast<u32>(_lines.size()), pct);
    BitmapCanvas::DrawTextRightAA(_topBackBuf.get(), kFontCaption, 248, 4, infoBuf, pal.accent);

    // Bottom footer glass bar + rounded interactive touch pills (Theme, Back)
    int footerY = 192 - BOT_FOOTER_H;
    BitmapCanvas::FillRect(_bottomBackBuf.get(), 0, footerY, 256, BOT_FOOTER_H, pal.barBg);
    BitmapCanvas::DrawHorizontalDivider(_bottomBackBuf.get(), 0, footerY, 256, pal.border, 140);
    BitmapCanvas::DrawTextAA(_bottomBackBuf.get(), kFontCaption, 8, footerY + 4,
        "Drag: Scroll  \x01  L/R: Page", pal.muted, 136);

    BitmapCanvas::DrawRoundedCard(_bottomBackBuf.get(), 150, footerY + 2, 48, BOT_FOOTER_H - 4, 6,
        pal.barBg, 255, pal.accent, 160);
    BitmapCanvas::DrawTextCenteredInBox(_bottomBackBuf.get(), kFontCaption, 150, footerY + 2, 48, BOT_FOOTER_H - 4,
        "Theme", pal.accent);

    BitmapCanvas::DrawRoundedCard(_bottomBackBuf.get(), 202, footerY + 2, 46, BOT_FOOTER_H - 4, 6,
        pal.accent, 255, pal.accent, 0);
    BitmapCanvas::DrawTextCenteredInBox(_bottomBackBuf.get(), kFontCaption, 202, footerY + 2, 46, BOT_FOOTER_H - 4,
        "Back", pal.onAccent);

    // Slim right-edge Aura scroll indicator on bottom screen
    if (maxScroll > 0)
    {
        int trackH = BOT_BODY_H - 6;
        int thumbH = std::clamp((trackH * TOTAL_DUAL_BODY_H) / (TOTAL_DUAL_BODY_H + maxScroll), 14, trackH);
        int thumbY = BOT_BODY_Y + 3 + ((trackH - thumbH) * scrollY) / maxScroll;
        BitmapCanvas::FillRoundedRect(_bottomBackBuf.get(), 250, BOT_BODY_Y + 3, 3, trackH, 1, pal.barBg, 180);
        BitmapCanvas::FillRoundedRect(_bottomBackBuf.get(), 250, thumbY, 3, thumbH, 1, pal.accent, 255);
    }

    DC_FlushRange(_topBackBuf.get(), 256 * 192 * 2);
    DC_FlushRange(_bottomBackBuf.get(), 256 * 192 * 2);
}

void TextViewerProcess::Run()
{
    _topBackBuf = std::make_unique_for_overwrite<u16[]>(256 * 192);
    _bottomBackBuf = std::make_unique_for_overwrite<u16[]>(256 * 192);

    LoadTextFile(ViewerRequest::GetTargetPath());
    int maxScroll = GetMaxScrollPx();
    _scroller.SetBounds(0, maxScroll);
    _scroller.SetImmediate(0);

    RenderFrame();
    _lastScrollY = _scroller.GetValue();
    _lastThemeIdx = _readerTheme;

    DualScreenBitmapDisplay display;
    display.Initialize(_topBackBuf.get(), _bottomBackBuf.get());
    gUiSoundService.Play(UiSound::Confirm);

    while (!_exit)
    {
        VBlank::Wait();
        _inputProvider.Sample();
        _inputRepeater.Update();

        maxScroll = GetMaxScrollPx();
        _scroller.SetBounds(0, maxScroll);

        if (_inputRepeater.Triggered(InputKey::B) || _inputRepeater.Triggered(InputKey::Start))
        {
            gUiSoundService.Play(UiSound::Cancel);
            Exit();
            break;
        }
        if (_inputRepeater.Triggered(InputKey::X))
        {
            _readerTheme = static_cast<u8>((_readerTheme + 1) % 3);
            gUiSoundService.Play(UiSound::ScrollTick);
        }

        if (_inputRepeater.Triggered(InputKey::DpadDown))
        {
            _scroller.AnimateTo(std::clamp(_scroller.GetTargetValue() + LINE_HEIGHT * 2, 0, maxScroll),
                8, &md::sys::motion::easing::standard);
        }
        else if (_inputRepeater.Triggered(InputKey::DpadUp))
        {
            _scroller.AnimateTo(std::clamp(_scroller.GetTargetValue() - LINE_HEIGHT * 2, 0, maxScroll),
                8, &md::sys::motion::easing::standard);
        }
        else if (_inputRepeater.Triggered(InputKey::R) || _inputRepeater.Triggered(InputKey::DpadRight))
        {
            _scroller.AnimateTo(std::clamp(_scroller.GetTargetValue() + TOTAL_DUAL_BODY_H, 0, maxScroll),
                14, &md::sys::motion::easing::standard);
            gUiSoundService.Play(UiSound::ScrollTick);
        }
        else if (_inputRepeater.Triggered(InputKey::L) || _inputRepeater.Triggered(InputKey::DpadLeft))
        {
            _scroller.AnimateTo(std::clamp(_scroller.GetTargetValue() - TOTAL_DUAL_BODY_H, 0, maxScroll),
                14, &md::sys::motion::easing::standard);
            gUiSoundService.Play(UiSound::ScrollTick);
        }

        Point touchPoint;
        if (_inputRepeater.Triggered(InputKey::Touch) && _inputRepeater.GetCurrentTouchPoint(touchPoint))
        {
            _penDown = true;
            _dragged = false;
            _penDownX = touchPoint.x;
            _penDownY = touchPoint.y;
            if (touchPoint.y < 192 - BOT_FOOTER_H)
                _scroller.BeginDrag(-touchPoint.y);
        }
        else if (_inputRepeater.Released(InputKey::Touch))
        {
            if (_penDown)
            {
                if (_penDownY >= 192 - BOT_FOOTER_H && !_dragged)
                {
                    if (_penDownX >= 200)
                    {
                        gUiSoundService.Play(UiSound::Cancel);
                        Exit();
                        break;
                    }
                    else if (_penDownX >= 148 && _penDownX < 200)
                    {
                        _readerTheme = static_cast<u8>((_readerTheme + 1) % 3);
                        gUiSoundService.Play(UiSound::ScrollTick);
                    }
                }
                else
                {
                    _scroller.EndDrag();
                }
            }
            _penDown = false;
            _dragged = false;
        }
        else if (_penDown && _inputRepeater.Current(InputKey::Touch) && _inputRepeater.GetCurrentTouchPoint(touchPoint))
        {
            if (std::abs(touchPoint.y - _penDownY) > 6 || std::abs(touchPoint.x - _penDownX) > 6)
                _dragged = true;
            if (_penDownY < 192 - BOT_FOOTER_H)
                _scroller.UpdateDrag(-touchPoint.y);
        }

        _scroller.Update();

        int curScroll = std::clamp(_scroller.GetValue(), 0, maxScroll);
        if (curScroll != _lastScrollY || _readerTheme != _lastThemeIdx)
        {
            RenderFrame();
            display.Present(_topBackBuf.get(), _bottomBackBuf.get());
            _lastScrollY = curScroll;
            _lastThemeIdx = _readerTheme;
        }
    }

    display.FadeOut();
    gProcessManager.Goto<App>();
}

void TextViewerProcess::Exit()
{
    _exit = true;
}
