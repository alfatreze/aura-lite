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
    constexpr int MAX_COLS = 40;
    constexpr int LINE_HEIGHT = 9;
    constexpr int MARGIN_X = 8;
    constexpr int TOP_HEADER_H = 16;
    constexpr int TOP_BODY_H = 176;     // 192 - 16
    constexpr int BOT_FOOTER_H = 14;
    constexpr int BOT_BODY_H = 178;     // 192 - 14
    constexpr int TOTAL_DUAL_BODY_H = TOP_BODY_H + BOT_BODY_H;

    struct ReaderPalette
    {
        u16 bg;
        u16 fg;
        u16 barBg;
        u16 barFg;
        u16 accent;
        u16 muted;
    };

    constexpr ReaderPalette READER_THEMES[3] =
    {
        // 0: Sakura Twilight
        {
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(22, 16, 26)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(244, 228, 236)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(38, 26, 44)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(255, 235, 244)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(255, 141, 184)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(168, 138, 160))
        },
        // 1: Warm Sepia
        {
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(244, 234, 214)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(58, 42, 28)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(226, 210, 184)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(48, 34, 20)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(180, 95, 75)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(135, 112, 88))
        },
        // 2: Daylight Blossom
        {
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(252, 246, 249)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(36, 26, 32)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(242, 224, 234)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(44, 24, 34)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(220, 92, 142)),
            BitmapCanvas::ToDs16(Rgb<8, 8, 8>(140, 112, 126))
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
        u32 cols = 0;
        while (i < _textLength && data[i] != '\n' && data[i] != '\r')
        {
            u32 step = (data[i] == '\t') ? 2 : 1;
            if (cols + step > MAX_COLS)
                break;
            if (data[i] == ' ')
            {
                lastSpace = i;
                hasSpace = true;
            }
            cols += step;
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
        if (drawY <= bodyTopY - 7 || drawY >= bodyTopY + bodyH)
            continue;
        const auto& span = _lines[idx];
        int x = MARGIN_X;
        for (u16 k = 0; k < span.length && x <= MARGIN_X + (MAX_COLS - 1) * 6; ++k)
        {
            char ch = text[span.offset + k];
            if (ch == '\t')
            {
                x += 12;
                continue;
            }
            if (static_cast<unsigned char>(ch) < 32 || static_cast<unsigned char>(ch) > 126)
                ch = '?';
            BitmapCanvas::DrawChar(buf, x, drawY, ch, fgColor);
            x += 6;
        }
    }
}

void TextViewerProcess::RenderFrame()
{
    const auto& pal = READER_THEMES[_readerTheme % 3];
    int scrollY = std::clamp(_scroller.GetValue(), 0, GetMaxScrollPx());

    BitmapCanvas::Clear(_topBackBuf.get(), pal.bg);
    BitmapCanvas::Clear(_bottomBackBuf.get(), pal.bg);

    // Body lines split continuously across Top and Bottom screens
    DrawScreenLines(_topBackBuf.get(), TOP_HEADER_H, TOP_BODY_H, scrollY, pal.bg, pal.fg);
    DrawScreenLines(_bottomBackBuf.get(), 0, BOT_BODY_H, scrollY + TOP_BODY_H, pal.bg, pal.fg);

    // Top header bar
    BitmapCanvas::FillRect(_topBackBuf.get(), 0, 0, 256, TOP_HEADER_H, pal.barBg);
    BitmapCanvas::FillRect(_topBackBuf.get(), 0, TOP_HEADER_H - 1, 256, 1, pal.accent);

    const char* path = ViewerRequest::GetTargetPath();
    const char* slash = strrchr(path, '/');
    const char* fileName = (slash && slash[1] != 0) ? slash + 1 : path;
    BitmapCanvas::DrawText(_topBackBuf.get(), 6, 4, fileName, 24, pal.barFg);

    int maxScroll = GetMaxScrollPx();
    int pct = maxScroll > 0 ? (scrollY * 100) / maxScroll : 100;
    int topLine = std::min<int>(_lines.size(), (scrollY / LINE_HEIGHT) + 1);
    char infoBuf[24];
    mini_snprintf(infoBuf, sizeof(infoBuf), "L%d/%u %d%%", topLine, static_cast<u32>(_lines.size()), pct);
    int infoX = 250 - static_cast<int>(strlen(infoBuf)) * 6;
    BitmapCanvas::DrawText(_topBackBuf.get(), infoX, 4, infoBuf, -1, pal.accent);

    // Bottom footer hint + interactive touch pills (THEME, BACK)
    BitmapCanvas::FillRect(_bottomBackBuf.get(), 0, 192 - BOT_FOOTER_H, 256, BOT_FOOTER_H, pal.barBg);
    BitmapCanvas::FillRect(_bottomBackBuf.get(), 0, 192 - BOT_FOOTER_H, 256, 1, pal.muted);
    BitmapCanvas::DrawText(_bottomBackBuf.get(), 6, 192 - BOT_FOOTER_H + 4,
        "Drag/Pad:Scroll  L/R:Page", 26, pal.muted);
    BitmapCanvas::FillRect(_bottomBackBuf.get(), 170, 192 - BOT_FOOTER_H + 2, 38, BOT_FOOTER_H - 3, pal.accent);
    BitmapCanvas::DrawText(_bottomBackBuf.get(), 174, 192 - BOT_FOOTER_H + 4, "THEME", 5, pal.barBg);
    BitmapCanvas::FillRect(_bottomBackBuf.get(), 212, 192 - BOT_FOOTER_H + 2, 38, BOT_FOOTER_H - 3, pal.accent);
    BitmapCanvas::DrawText(_bottomBackBuf.get(), 219, 192 - BOT_FOOTER_H + 4, "BACK", 4, pal.barBg);

    // Slim right-edge scroll indicator on bottom screen
    if (maxScroll > 0)
    {
        int trackH = BOT_BODY_H - 8;
        int thumbH = std::clamp((trackH * TOTAL_DUAL_BODY_H) / (TOTAL_DUAL_BODY_H + maxScroll), 12, trackH);
        int thumbY = 4 + ((trackH - thumbH) * scrollY) / maxScroll;
        BitmapCanvas::FillRect(_bottomBackBuf.get(), 252, 4, 2, trackH, pal.barBg);
        BitmapCanvas::FillRect(_bottomBackBuf.get(), 251, thumbY, 4, thumbH, pal.accent);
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
            _scroller.AnimateTo(std::clamp(_scroller.GetTargetValue() + TOTAL_DUAL_BODY_H - LINE_HEIGHT * 2, 0, maxScroll),
                14, &md::sys::motion::easing::standard);
            gUiSoundService.Play(UiSound::ScrollTick);
        }
        else if (_inputRepeater.Triggered(InputKey::L) || _inputRepeater.Triggered(InputKey::DpadLeft))
        {
            _scroller.AnimateTo(std::clamp(_scroller.GetTargetValue() - (TOTAL_DUAL_BODY_H - LINE_HEIGHT * 2), 0, maxScroll),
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
                    if (_penDownX >= 210)
                    {
                        gUiSoundService.Play(UiSound::Cancel);
                        Exit();
                        break;
                    }
                    else if (_penDownX >= 168 && _penDownX < 210)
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
