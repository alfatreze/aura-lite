#include "common.h"
#include <algorithm>
#include <string.h>
#include <nds/arm9/cache.h>
#include "core/mini-printf.h"
#include "core/StringUtil.h"
#include "rtcIpc.h"
#include "bgm/UiSoundService.h"
#include "services/process/ProcessManager.h"
#include "themes/sakura/SakuraColorPalette.h"
#include "App.h"
#include "BitmapCanvas.h"
#include "DualScreenBitmapDisplay.h"
#include "ActivityLogProcess.h"

namespace
{
    u8 daysInMonth(u16 year, u8 month)
    {
        static constexpr u8 DAYS[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
        if (month < 1 || month > 12)
            return 30;
        u8 d = DAYS[month - 1];
        if (month == 2 && (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0)))
            d = 29;
        return d;
    }

    void stepDateBack(u16& year, u8& month, u8& day)
    {
        if (day > 1)
        {
            day--;
            return;
        }
        if (month > 1)
        {
            month--;
            day = daysInMonth(year, month);
            return;
        }
        if (year > 2000)
            year--;
        month = 12;
        day = 31;
    }

    const char* extractFileName(const char* path)
    {
        if (!path)
            return "";
        const char* slash = strrchr(path, '/');
        return slash ? (slash + 1) : path;
    }

    void formatPackedDate(u16 packed, char* outBuf, u32 maxLen)
    {
        if (packed == 0)
        {
            StringUtil::Copy(outBuf, "--/--/--", maxLen);
            return;
        }
        u16 y = 2000;
        u8 m = 1;
        u8 d = 1;
        AppSettings::UnpackDate(packed, y, m, d);
        mini_snprintf(outBuf, maxLen, "%02u/%02u/%02u", m, d, static_cast<unsigned>(y % 100));
    }
}

ActivityLogProcess::ActivityLogProcess(IAppSettingsService& appSettingsService)
    : _appSettingsService(appSettingsService)
    , _inputProvider(&_keyInputSource, &_touchInputSource)
    , _inputRepeater(&_inputProvider,
        InputKey::DpadUp | InputKey::DpadDown | InputKey::L | InputKey::R,
        20, 5) { }

void ActivityLogProcess::BuildPalette()
{
    Rgb<8, 8, 8> primary;
    bool darkMode = true;
    {
        AppSettingsGuard lock(&_appSettingsService);
        SakuraColorPalette::ResolveForStandalone(_appSettingsService.GetAppSettings(), primary, darkMode);
    }

    if (darkMode)
    {
        _pal.bg = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(18, 14, 24));
        _pal.barBg = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(32, 22, 42));
        _pal.cardBg = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(30, 22, 40));
        _pal.selBg = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(54, 38, 68));
        _pal.border = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(64, 48, 82));
        _pal.text = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(246, 236, 244));
        _pal.muted = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(168, 148, 174));
        _pal.track = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(48, 36, 62));
    }
    else
    {
        _pal.bg = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(252, 246, 249));
        _pal.barBg = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(240, 224, 234));
        _pal.cardBg = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(248, 236, 242));
        _pal.selBg = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(238, 212, 226));
        _pal.border = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(212, 186, 200));
        _pal.text = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(40, 30, 38));
        _pal.muted = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(124, 104, 118));
        _pal.track = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(228, 208, 218));
    }
    _pal.accent = BitmapCanvas::ToDs16(primary);
    _pal.gold = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(244, 194, 68));
    _pal.silver = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(190, 198, 212));
    _pal.bronze = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(212, 142, 92));
}

void ActivityLogProcess::LoadStats()
{
    _rankingItems.clear();
    _recentItems.clear();
    _totalPlays = 0;

    rtc_datetime_t dt { };
    rtc_readDateTime(&dt);
    u16 y = static_cast<u16>(2000 + dt.date.year);
    u8 m = dt.date.month;
    u8 d = dt.date.monthDay;

    for (int i = 13; i >= 0; --i)
    {
        _dayPacked[i] = AppSettings::PackDate(y, m, d);
        _dayCounts[i] = 0;
        stepDateBack(y, m, d);
    }

    {
        AppSettingsGuard lock(&_appSettingsService);
        const auto& settings = _appSettingsService.GetAppSettings();
        _favoritesCount = settings.favorites.size();

        for (const auto& entry : settings.gameMeta)
        {
            if (entry.playCount == 0)
                continue;
            _totalPlays += entry.playCount;

            StatItem item { };
            StringUtil::CleanRomDisplayName(item.title, extractFileName(entry.path.GetString()), sizeof(item.title));
            item.playCount = entry.playCount;
            item.firstPlayedDate = entry.firstPlayedDate;
            item.lastPlayedDate = entry.lastPlayedDate;
            _rankingItems.push_back(item);
        }

        for (const auto& dl : settings.dailyLog)
        {
            for (int i = 0; i < 14; ++i)
            {
                if (_dayPacked[i] == dl.packedDate)
                {
                    _dayCounts[i] = dl.launches;
                    break;
                }
            }
        }
    }

    _maxDayCount = 1;
    for (int i = 0; i < 14; ++i)
    {
        if (_dayCounts[i] > _maxDayCount)
            _maxDayCount = _dayCounts[i];
    }

    _recentItems = _rankingItems;

    std::sort(_rankingItems.begin(), _rankingItems.end(), [] (const StatItem& a, const StatItem& b)
    {
        if (a.playCount != b.playCount)
            return a.playCount > b.playCount;
        return a.lastPlayedDate > b.lastPlayedDate;
    });

    std::sort(_recentItems.begin(), _recentItems.end(), [] (const StatItem& a, const StatItem& b)
    {
        if (a.lastPlayedDate != b.lastPlayedDate)
            return a.lastPlayedDate > b.lastPlayedDate;
        return a.playCount > b.playCount;
    });

    ClampSelectionAndScroll();
}

void ActivityLogProcess::SwitchTab(int tab)
{
    int next = (tab == 1) ? 1 : 0;
    if (next == _tab)
        return;
    _tab = next;
    _selectedIdx = 0;
    _scrollRow = 0;
    ClampSelectionAndScroll();
    gUiSoundService.Play(UiSound::ScrollTick);
}

void ActivityLogProcess::ClampSelectionAndScroll()
{
    int count = static_cast<int>(ActiveItems().size());
    if (count == 0)
    {
        _selectedIdx = 0;
        _scrollRow = 0;
        return;
    }
    _selectedIdx = std::clamp(_selectedIdx, 0, count - 1);
    int maxScroll = std::max(0, count - VISIBLE_ROWS);
    if (_selectedIdx < _scrollRow)
        _scrollRow = _selectedIdx;
    else if (_selectedIdx >= _scrollRow + VISIBLE_ROWS)
        _scrollRow = _selectedIdx - VISIBLE_ROWS + 1;
    _scrollRow = std::clamp(_scrollRow, 0, maxScroll);
}

void ActivityLogProcess::RenderTopScreen()
{
    u16* buf = _topBackBuf.get();
    BitmapCanvas::Clear(buf, _pal.bg);

    // Header bar
    BitmapCanvas::FillRect(buf, 0, 0, 256, 21, _pal.barBg);
    BitmapCanvas::FillRect(buf, 0, 21, 256, 1, _pal.border);
    BitmapCanvas::DrawText(buf, 8, 7, "3DS ACTIVITY LOG", 20, _pal.accent);
    BitmapCanvas::DrawText(buf, 174, 7, _tab == 0 ? "MOST PLAYED" : "RECENT", 12, _pal.muted);

    // 3 KPI summary cards (y = 28..64)
    auto drawKpi = [&] (int x, const char* label, u32 value)
    {
        BitmapCanvas::FillRect(buf, x, 28, 76, 36, _pal.border);
        BitmapCanvas::FillRect(buf, x + 1, 29, 74, 34, _pal.cardBg);
        BitmapCanvas::FillRect(buf, x + 1, 29, 74, 2, _pal.accent);
        BitmapCanvas::DrawText(buf, x + 6, 35, label, 11, _pal.muted);
        char valBuf[12];
        mini_snprintf(valBuf, sizeof(valBuf), "%u", static_cast<unsigned>(value));
        BitmapCanvas::DrawText(buf, x + 6, 49, valBuf, 11, _pal.text);
    };
    drawKpi(8, "TOTAL PLAYS", _totalPlays);
    drawKpi(90, "TITLES", static_cast<u32>(_rankingItems.size()));
    drawKpi(172, "FAVORITES", _favoritesCount);

    // 14-Day Daily Play Bar Chart (y = 70..136)
    BitmapCanvas::FillRect(buf, 8, 70, 240, 66, _pal.border);
    BitmapCanvas::FillRect(buf, 9, 71, 238, 64, _pal.cardBg);
    BitmapCanvas::DrawText(buf, 14, 76, "LAST 14 DAYS", 16, _pal.muted);

    char peakStr[16];
    mini_snprintf(peakStr, sizeof(peakStr), "Today:%u Peak:%u", _dayCounts[13], _maxDayCount);
    BitmapCanvas::DrawText(buf, 140, 76, peakStr, 17, _pal.text);

    constexpr int CHART_BASE_Y = 128;
    constexpr int MAX_BAR_H = 38;
    for (int i = 0; i < 14; ++i)
    {
        int bx = 18 + i * 16;
        BitmapCanvas::FillRect(buf, bx, CHART_BASE_Y - MAX_BAR_H, 10, MAX_BAR_H, _pal.track);
        if (_dayCounts[i] > 0)
        {
            int h = std::max(3, static_cast<int>((_dayCounts[i] * MAX_BAR_H) / _maxDayCount));
            u16 col = (i == 13) ? _pal.accent : _pal.silver;
            BitmapCanvas::FillRect(buf, bx, CHART_BASE_Y - h, 10, h, col);
        }
    }
    BitmapCanvas::FillRect(buf, 16, CHART_BASE_Y + 1, 224, 1, _pal.border);

    // Selected title detail card (y = 142..186)
    BitmapCanvas::FillRect(buf, 8, 142, 240, 44, _pal.border);
    BitmapCanvas::FillRect(buf, 9, 143, 238, 42, _pal.cardBg);
    BitmapCanvas::FillRect(buf, 9, 143, 3, 42, _pal.accent);

    const auto& items = ActiveItems();
    if (items.empty())
    {
        BitmapCanvas::DrawText(buf, 16, 152, "No launch history recorded yet.", 36, _pal.text);
        BitmapCanvas::DrawText(buf, 16, 166, "Launch games to populate stats!", 36, _pal.muted);
    }
    else
    {
        const auto& sel = items[_selectedIdx];
        BitmapCanvas::DrawText(buf, 16, 148, sel.title, 36, _pal.text);

        char firstStr[12];
        char lastStr[12];
        formatPackedDate(sel.firstPlayedDate, firstStr, sizeof(firstStr));
        formatPackedDate(sel.lastPlayedDate, lastStr, sizeof(lastStr));

        char metaLine[48];
        mini_snprintf(metaLine, sizeof(metaLine), "Plays:%u 1st:%s Last:%s",
            sel.playCount, firstStr, lastStr);
        BitmapCanvas::DrawText(buf, 16, 164, metaLine, 38, _pal.muted);
    }

    BitmapCanvas::DrawText(buf, 8, 178, "Tap/Pad:Select L/R:Tab B/START:Exit", 39, _pal.muted);

    DC_FlushRange(buf, 256 * 192 * 2);
}

void ActivityLogProcess::RenderBottomScreen()
{
    u16* buf = _bottomBackBuf.get();
    BitmapCanvas::Clear(buf, _pal.bg);

    // Tab bar (y = 0..22)
    BitmapCanvas::FillRect(buf, 0, 0, 256, BAR_H - 1, _pal.barBg);
    BitmapCanvas::FillRect(buf, 0, BAR_H - 1, 256, 1, _pal.border);

    auto drawTab = [&] (int x, int w, const char* label, bool active)
    {
        BitmapCanvas::FillRect(buf, x, 3, w, 17, _pal.border);
        BitmapCanvas::FillRect(buf, x + 1, 4, w - 2, 15, active ? _pal.accent : _pal.cardBg);
        int textLen = static_cast<int>(strlen(label));
        int tx = x + std::max(2, (w - textLen * 6) / 2);
        BitmapCanvas::DrawText(buf, tx, 8, label, 12, active ? _pal.bg : _pal.text);
    };

    drawTab(4, 82, "RANKING", _tab == 0);
    drawTab(90, 82, "RECENT", _tab == 1);
    drawTab(206, 46, "EXIT", false);

    const auto& items = ActiveItems();
    if (items.empty())
    {
        BitmapCanvas::DrawText(buf, 36, 94, "No games played yet.", 30, _pal.muted);
        DC_FlushRange(buf, 256 * 192 * 2);
        return;
    }

    u16 topPlays = 1;
    for (const auto& item : items)
    {
        if (item.playCount > topPlays)
            topPlays = item.playCount;
    }

    for (int r = 0; r < VISIBLE_ROWS; ++r)
    {
        int idx = _scrollRow + r;
        if (idx >= static_cast<int>(items.size()))
            break;

        const auto& it = items[idx];
        int ry = BAR_H + 2 + r * ROW_H;
        bool selected = (idx == _selectedIdx);
        u16 rowBg = selected ? _pal.selBg : _pal.cardBg;

        BitmapCanvas::FillRect(buf, 6, ry, 244, 21, selected ? _pal.accent : _pal.border);
        BitmapCanvas::FillRect(buf, 7, ry + 1, 242, 19, rowBg);

        u16 rankColor = _pal.muted;
        if (idx == 0) rankColor = _pal.gold;
        else if (idx == 1) rankColor = _pal.silver;
        else if (idx == 2) rankColor = _pal.bronze;

        char rankBuf[8];
        mini_snprintf(rankBuf, sizeof(rankBuf), "#%d", idx + 1);
        BitmapCanvas::DrawText(buf, 11, ry + 7, rankBuf, 4, rankColor);

        BitmapCanvas::DrawText(buf, 36, ry + 7, it.title, 22, _pal.text);

        // Mini horizontal play bar
        constexpr int BAR_X = 172;
        constexpr int BAR_W = 44;
        BitmapCanvas::FillRect(buf, BAR_X, ry + 8, BAR_W, 5, _pal.track);
        int fillW = std::max(2, static_cast<int>((it.playCount * BAR_W) / topPlays));
        BitmapCanvas::FillRect(buf, BAR_X, ry + 8, fillW, 5, _pal.accent);

        char countBuf[8];
        mini_snprintf(countBuf, sizeof(countBuf), "%ux", it.playCount);
        BitmapCanvas::DrawText(buf, 222, ry + 7, countBuf, 5, selected ? _pal.accent : _pal.text);
    }

    DC_FlushRange(buf, 256 * 192 * 2);
}

void ActivityLogProcess::Run()
{
    _topBackBuf = std::make_unique_for_overwrite<u16[]>(256 * 192);
    _bottomBackBuf = std::make_unique_for_overwrite<u16[]>(256 * 192);

    BuildPalette();
    LoadStats();
    RenderTopScreen();
    RenderBottomScreen();

    DualScreenBitmapDisplay display;
    display.Initialize(_topBackBuf.get(), _bottomBackBuf.get());
    gUiSoundService.Play(UiSound::DrawerSlide);

    while (!_exit)
    {
        VBlank::Wait();
        _inputProvider.Sample();
        _inputRepeater.Update();

        bool redraw = false;
        const auto& items = ActiveItems();
        int count = static_cast<int>(items.size());

        if (_inputRepeater.Triggered(InputKey::B) || _inputRepeater.Triggered(InputKey::Start))
        {
            gUiSoundService.Play(UiSound::Cancel);
            Exit();
            break;
        }
        if (_inputRepeater.Triggered(InputKey::L) || _inputRepeater.Triggered(InputKey::DpadLeft))
        {
            SwitchTab(0);
            redraw = true;
        }
        else if (_inputRepeater.Triggered(InputKey::R) || _inputRepeater.Triggered(InputKey::DpadRight))
        {
            SwitchTab(1);
            redraw = true;
        }

        if (_inputRepeater.Triggered(InputKey::DpadDown) && count > 0)
        {
            _selectedIdx = (_selectedIdx + 1) % count;
            ClampSelectionAndScroll();
            gUiSoundService.Play(UiSound::ScrollTick);
            redraw = true;
        }
        else if (_inputRepeater.Triggered(InputKey::DpadUp) && count > 0)
        {
            _selectedIdx = (_selectedIdx - 1 + count) % count;
            ClampSelectionAndScroll();
            gUiSoundService.Play(UiSound::ScrollTick);
            redraw = true;
        }

        Point pt;
        if (_inputRepeater.Triggered(InputKey::Touch) && _inputRepeater.GetCurrentTouchPoint(pt))
        {
            if (pt.y < BAR_H)
            {
                if (pt.x >= 4 && pt.x <= 86)
                {
                    SwitchTab(0);
                    redraw = true;
                }
                else if (pt.x >= 90 && pt.x <= 172)
                {
                    SwitchTab(1);
                    redraw = true;
                }
                else if (pt.x >= 206 && pt.x <= 252)
                {
                    gUiSoundService.Play(UiSound::Cancel);
                    Exit();
                    break;
                }
            }
            else
            {
                _penDown = true;
                _dragged = false;
                _penStartY = pt.y;
                _penLastY = pt.y;
                _dragAccum = 0;
            }
        }
        else if (_penDown && _inputRepeater.Current(InputKey::Touch) && _inputRepeater.GetCurrentTouchPoint(pt))
        {
            int dy = pt.y - _penLastY;
            _penLastY = pt.y;
            if (std::abs(pt.y - _penStartY) > 6)
                _dragged = true;

            if (_dragged && count > VISIBLE_ROWS)
            {
                _dragAccum += dy;
                int maxScroll = std::max(0, count - VISIBLE_ROWS);
                while (_dragAccum <= -ROW_H && _scrollRow < maxScroll)
                {
                    _scrollRow++;
                    _dragAccum += ROW_H;
                    redraw = true;
                    gUiSoundService.Play(UiSound::ScrollTick);
                }
                while (_dragAccum >= ROW_H && _scrollRow > 0)
                {
                    _scrollRow--;
                    _dragAccum -= ROW_H;
                    redraw = true;
                    gUiSoundService.Play(UiSound::ScrollTick);
                }
            }
        }
        else if (_inputRepeater.Released(InputKey::Touch))
        {
            if (_penDown && !_dragged && _penLastY >= BAR_H + 2 && count > 0)
            {
                int row = (_penLastY - (BAR_H + 2)) / ROW_H;
                int idx = _scrollRow + row;
                if (row >= 0 && row < VISIBLE_ROWS && idx < count)
                {
                    if (idx != _selectedIdx)
                    {
                        _selectedIdx = idx;
                        ClampSelectionAndScroll();
                        redraw = true;
                    }
                    gUiSoundService.Play(UiSound::ScrollTick);
                }
            }
            _penDown = false;
            _dragged = false;
        }

        if (redraw)
        {
            RenderTopScreen();
            RenderBottomScreen();
            display.Present(_topBackBuf.get(), _bottomBackBuf.get());
        }
    }

    display.FadeOut();
    gProcessManager.Goto<App>();
}

void ActivityLogProcess::Exit()
{
    _exit = true;
}
