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
#include "ViewerRequest.h"
#include "services/loader/ProfileActivity.h"

namespace
{
    struct HeaderTab
    {
        int x;
        int width;
        // Two pixels of horizontal padding meet halfway between adjacent pills.
        constexpr bool Hit(int px) const { return px >= x - 2 && px < x + width + 2; }
    };
    constexpr HeaderTab rankingTab { 6, 78 };
    constexpr HeaderTab recentTab { 88, 78 };
    constexpr HeaderTab exitTab { 204, 46 };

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

    Rgb<8, 8, 8> inkAccent = SakuraColorPalette::ContrastAccentInk(primary, darkMode);
    _pal.darkMode = darkMode;
    _pal.accR = primary.r;
    _pal.accG = primary.g;
    _pal.accB = primary.b;

    if (darkMode)
    {
        _pal.bg = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(18, 13, 28));
        _pal.glass = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(255, 255, 255));
        _pal.cardBg = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(32, 24, 46));
        _pal.selBg = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(58, 38, 72));
        _pal.border = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(88, 66, 112));
        _pal.text = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(249, 243, 252));
        _pal.muted = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(176, 158, 194));
        _pal.track = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(48, 36, 66));
        _pal.onAccent = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(20, 12, 28));
    }
    else
    {
        _pal.bg = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(252, 246, 251));
        _pal.glass = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(92, 68, 116));
        _pal.cardBg = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(255, 252, 254));
        _pal.selBg = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(244, 224, 238));
        _pal.border = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(198, 174, 206));
        _pal.text = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(32, 22, 40));
        _pal.muted = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(110, 92, 124));
        _pal.track = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(228, 214, 230));
        _pal.onAccent = BitmapCanvas::ToDs16(Rgb<8, 8, 8>(255, 252, 255));
    }
    _pal.accent = BitmapCanvas::ToDs16(inkAccent);
    _pal.gold = BitmapCanvas::ToDs16(darkMode ? Rgb<8, 8, 8>(255, 214, 112) : Rgb<8, 8, 8>(192, 124, 8));
    _pal.silver = BitmapCanvas::ToDs16(darkMode ? Rgb<8, 8, 8>(204, 212, 228) : Rgb<8, 8, 8>(92, 102, 122));
    _pal.bronze = BitmapCanvas::ToDs16(darkMode ? Rgb<8, 8, 8>(226, 154, 104) : Rgb<8, 8, 8>(164, 92, 46));
}

void ActivityLogProcess::LoadStats()
{
    _rankingItems.clear();
    _recentItems.clear();
    _totalPlays = 0;

    rtc_datetime_t dt { };
    rtc_readDateTime(&dt);

    {
        AppSettingsGuard lock(&_appSettingsService);
        _favoritesCount = _appSettingsService.GetAppSettings().favorites.size();
    }
    {
        ProfileActivity activity;
        _activityError = !LoadProfileActivity(ViewerRequest::GetTargetPath(), activity);
        AppSettings dates;
        dates.dailyLog.swap(activity.days);
        u16 anchorPacked = dates.ResolveActivityAnchorDate(
            static_cast<u16>(2000 + dt.date.year), dt.date.month, dt.date.monthDay);

        u16 y = 2000;
        u8 m = 1;
        u8 d = 1;
        AppSettings::UnpackDate(anchorPacked, y, m, d);
        for (int i = 13; i >= 0; --i)
        {
            _dayPacked[i] = AppSettings::PackDate(y, m, d);
            _dayCounts[i] = 0;
            AppSettings::StepDateBack(y, m, d);
        }

        for (const auto& entry : activity.games)
        {
            _totalPlays += std::min(static_cast<u32>(UINT32_MAX - _totalPlays), entry.playCount);

            StatItem item { };
            if (entry.title.empty())
                StringUtil::CleanRomDisplayName(item.title, extractFileName(entry.id.c_str()), sizeof(item.title));
            else
                StringUtil::Copy(item.title, entry.title.c_str(), sizeof(item.title));
            item.id = entry.id;
            item.localLaunch = entry.pathHash != 0 && entry.playCount > 0;
            item.playMinutes = entry.playMinutes;
            item.playCount = entry.playCount;
            item.firstPlayedDate = entry.firstPlayedDate;
            item.lastPlayedDate = entry.lastPlayedDate;
            _rankingItems.push_back(item);
            if (item.lastPlayedDate) _recentItems.push_back(item);
        }

        for (const auto& dl : dates.dailyLog)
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

    _maxDayCount = 0;
    for (int i = 0; i < 14; ++i)
    {
        if (_dayCounts[i] > _maxDayCount)
            _maxDayCount = _dayCounts[i];
    }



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
    if (_pal.darkMode)
        BitmapCanvas::RenderAuraBackdrop(buf, 22, 16, 35, 32, 22, 50, 128, 70, 100, _pal.accR, _pal.accG, _pal.accB, 46, 44, 24);
    else
        BitmapCanvas::RenderAuraBackdrop(buf, 253, 247, 253, 242, 232, 246, 128, 70, 100, _pal.accR, _pal.accG, _pal.accB, 42, 44, 22);

    // Header
    BitmapCanvas::DrawTextAA(buf, kFontBody, 10, 4, "Activity Log", _pal.accent);
    BitmapCanvas::DrawTextRightAA(buf, kFontCaption, 246, 5, _tab == 0 ? "Most Played" : "Recent", _pal.muted);

    // 3 Aura rounded KPI cards (y = 22..58)
    auto drawKpi = [&] (int x, const char* label, u32 value)
    {
        BitmapCanvas::DrawRoundedCard(buf, x, 22, 76, 36, 9, _pal.cardBg, _pal.darkMode ? 210 : 235, _pal.glass, 32);
        BitmapCanvas::DrawHorizontalDivider(buf, x + 8, 23, 60, _pal.accent, 185);
        BitmapCanvas::DrawTextCenteredInBox(buf, kFontCaption, x, 26, 76, 12, label, _pal.muted);
        char valBuf[12];
        mini_snprintf(valBuf, sizeof(valBuf), "%u", static_cast<unsigned>(value));
        const auto& font = BitmapCanvas::MeasureTextAA(kFontTitle, valBuf) <= 68 ? kFontTitle : kFontCaption;
        BitmapCanvas::DrawTextCenteredInBox(buf, font, x, 37, 76, 19, valBuf, _pal.text, 72);
    };
    drawKpi(8, "Total Plays", _totalPlays);
    drawKpi(90, "Titles", static_cast<u32>(_rankingItems.size()));
    drawKpi(172, "Favorites", _favoritesCount);

    // 14-Day Daily Play Bar Chart (y = 63..128)
    BitmapCanvas::DrawRoundedCard(buf, 8, 63, 240, 65, 10, _pal.cardBg, _pal.darkMode ? 210 : 235, _pal.glass, 32);
    BitmapCanvas::DrawTextAA(buf, kFontCaption, 16, 67, "14 days on card", _pal.muted);

    char peakStr[36];
    mini_snprintf(peakStr, sizeof(peakStr), "Latest: %u  \x01  Peak: %u", _dayCounts[13], _maxDayCount);
    if (BitmapCanvas::MeasureTextAA(kFontCaption, peakStr) > 132)
        mini_snprintf(peakStr, sizeof(peakStr), "Now %u  Peak %u", _dayCounts[13], _maxDayCount);
    BitmapCanvas::DrawTextRightAA(buf, kFontCaption, 240, 67, peakStr, _pal.text, 132);

    constexpr int CHART_BASE_Y = 121;
    constexpr int MAX_BAR_H = 36;
    for (int i = 0; i < 14; ++i)
    {
        int bx = 18 + i * 16;
        BitmapCanvas::FillRoundedRect(buf, bx, CHART_BASE_Y - MAX_BAR_H, 10, MAX_BAR_H, 3, _pal.track, 160);
        if (_dayCounts[i] > 0)
        {
            int h = std::max(5, static_cast<int>((_dayCounts[i] * MAX_BAR_H) / _maxDayCount));
            u16 col = (i == 13) ? _pal.accent : BitmapCanvas::BlendRgb15(_pal.silver, _pal.accent, 90);
            BitmapCanvas::FillRoundedRect(buf, bx, CHART_BASE_Y - h, 10, h, 3, col, 255);
        }
    }

    // Selected title detail card (y = 133..172) -- plenty of space above y=177 footer!
    BitmapCanvas::DrawRoundedCard(buf, 8, 133, 240, 39, 10, _pal.cardBg, _pal.darkMode ? 218 : 238, _pal.accent, 65);

    const auto& items = ActiveItems();
    if (items.empty())
    {
        BitmapCanvas::DrawTextAA(buf, kFontBody, 18, 138, _activityError ? "Activity unavailable" : "No launch history yet", _pal.text);
        BitmapCanvas::DrawTextAA(buf, kFontCaption, 18, 154, _activityError ? "Check this profile in Aura Lens." : "Play on this card to see activity.", _pal.muted);
    }
    else
    {
        const auto& sel = items[_selectedIdx];
        BitmapCanvas::DrawTextAA(buf, kFontBody, 18, 138, sel.title, _pal.text, 220);

        char lastStr[12];
        formatPackedDate(sel.lastPlayedDate, lastStr, sizeof(lastStr));
        char metaLine[64];
        if (_enterMinutes)
            mini_snprintf(metaLine, sizeof(metaLine), "Add %u min to %u recorded min?",
                static_cast<unsigned>(_extraMinutes), static_cast<unsigned>(sel.playMinutes));
        else if (!sel.playMinutes)
            mini_snprintf(metaLine, sizeof(metaLine), "%u launches  Time not reported", static_cast<unsigned>(sel.playCount));
        else if (sel.lastPlayedDate)
            mini_snprintf(metaLine, sizeof(metaLine), "%u plays  %u min  Last %s",
                static_cast<unsigned>(sel.playCount), static_cast<unsigned>(sel.playMinutes), lastStr);
        else
            mini_snprintf(metaLine, sizeof(metaLine), "%u plays  %u min",
                static_cast<unsigned>(sel.playCount), static_cast<unsigned>(sel.playMinutes));
        if (BitmapCanvas::MeasureTextAA(kFontCaption, metaLine) > 220)
        {
            if (_enterMinutes)
                mini_snprintf(metaLine, sizeof(metaLine), "Add %u min to %u min?",
                    static_cast<unsigned>(_extraMinutes), static_cast<unsigned>(sel.playMinutes));
            else if (!sel.playMinutes)
                mini_snprintf(metaLine, sizeof(metaLine), "%u plays  Time unknown", static_cast<unsigned>(sel.playCount));
            else
                mini_snprintf(metaLine, sizeof(metaLine), "%u plays  %u min",
                    static_cast<unsigned>(sel.playCount), static_cast<unsigned>(sel.playMinutes));
        }
        BitmapCanvas::DrawTextAA(buf, kFontCaption, 18, 155, metaLine, _pal.muted, 220);
    }

    // Cleanly positioned outside cards with zero collision
    const bool mayLog = !items.empty() && items[_selectedIdx].localLaunch && !_activityError;
    const char* hint = _enterMinutes ? "Pad: +/-1 or 10   A: Add   B: Cancel" :
        _logResult ? _logResult : mayLog ? "Y: Add missing time   L/R: Tab   B: Exit" :
        _rankingItems.empty() ? "B: Exit" : "L/R: Tab   B: Exit";
    BitmapCanvas::DrawTextCenteredAA(buf, kFontCaption, 128, 177, hint, _pal.muted);

    DC_FlushRange(buf, 256 * 192 * 2);
}

void ActivityLogProcess::RenderBottomScreen()
{
    u16* buf = _bottomBackBuf.get();
    if (_pal.darkMode)
        BitmapCanvas::RenderAuraBackdrop(buf, 24, 18, 38, 16, 12, 26, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    else
        BitmapCanvas::RenderAuraBackdrop(buf, 252, 245, 252, 240, 228, 244, 0, 0, 0, 0, 0, 0, 0, 0, 0);

    // Header segmented tabs + Exit pill
    auto drawTab = [&] (HeaderTab tab, const char* label, bool active)
    {
        const int x = tab.x, w = tab.width;
        if (active)
            BitmapCanvas::FillRoundedRect(buf, x, 3, w, 17, 8, _pal.accent, 255);
        else
            BitmapCanvas::DrawRoundedCard(buf, x, 3, w, 17, 8, _pal.glass, 22, _pal.glass, 38);
        BitmapCanvas::DrawTextCenteredInBox(buf, kFontCaption, x, 3, w, 17, label, active ? _pal.onAccent : _pal.text);
    };

    drawTab(rankingTab, "Ranking", _tab == 0);
    drawTab(recentTab, "Recent", _tab == 1);
    drawTab(exitTab, "Exit", false);

    const auto& items = ActiveItems();
    if (items.empty())
    {
        BitmapCanvas::DrawTextCenteredAA(buf, kFontBody, 128, 92, _activityError ? "Check profile activity" : "No games played yet", _pal.muted);
        DC_FlushRange(buf, 256 * 192 * 2);
        return;
    }

    u32 topPlays = 1;
    for (const auto& item : items)
    {
        if (item.playCount > topPlays)
            topPlays = item.playCount;
    }

    // Keep the numeric column clear even for imported 32-bit launch totals.
    char countBuf[12];
    mini_snprintf(countBuf, sizeof(countBuf), "%ux", static_cast<unsigned>(topPlays));
    constexpr int BAR_X = 172;
    const int countX = 244 - BitmapCanvas::MeasureTextAA(kFontCaption, countBuf);
    const int barWidth = std::min(42, countX - 5 - BAR_X);
    const int titleEnd = std::min(BAR_X - 7, countX - 5);

    for (int r = 0; r < VISIBLE_ROWS; ++r)
    {
        int idx = _scrollRow + r;
        if (idx >= static_cast<int>(items.size()))
            break;

        const auto& it = items[idx];
        int ry = BAR_H + 2 + r * ROW_H;
        bool selected = (idx == _selectedIdx);

        if (selected)
            BitmapCanvas::DrawRoundedCard(buf, 6, ry, 244, 21, 7, _pal.selBg, 220, _pal.accent, 235);
        else
            BitmapCanvas::DrawRoundedCard(buf, 6, ry, 244, 21, 7, _pal.cardBg, _pal.darkMode ? 185 : 225, _pal.glass, 26);

        u16 rankColor = _pal.muted;
        if (idx == 0) rankColor = _pal.gold;
        else if (idx == 1) rankColor = _pal.silver;
        else if (idx == 2) rankColor = _pal.bronze;

        char rankBuf[16];
        mini_snprintf(rankBuf, sizeof(rankBuf), "#%d", idx + 1);
        const int rankWidth = std::max(24, BitmapCanvas::MeasureTextAA(kFontCaption, rankBuf));
        BitmapCanvas::DrawTextCenteredInBox(buf, kFontCaption, 9, ry, rankWidth, 21, rankBuf, rankColor);

        const int titleX = 11 + rankWidth;
        BitmapCanvas::DrawTextAA(buf, kFontBody, titleX, BitmapCanvas::DrawTextVertCenteredY(kFontBody, ry, 21),
            it.title, _pal.text, titleEnd - titleX);

        if (barWidth >= 8)
        {
            BitmapCanvas::FillRoundedRect(buf, BAR_X, ry + 8, barWidth, 5, 2, _pal.track, 200);
            int fillW = std::max(4, static_cast<int>((static_cast<u64>(it.playCount) * barWidth) / topPlays));
            BitmapCanvas::FillRoundedRect(buf, BAR_X, ry + 8, fillW, 5, 2, _pal.accent, 255);
        }

        mini_snprintf(countBuf, sizeof(countBuf), "%ux", static_cast<unsigned>(it.playCount));
        BitmapCanvas::DrawTextRightAA(buf, kFontCaption, 244, BitmapCanvas::DrawTextVertCenteredY(kFontCaption, ry, 21),
            countBuf, selected ? _pal.accent : _pal.text);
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

        if (_enterMinutes || (count && !_activityError && items[_selectedIdx].localLaunch &&
            _inputRepeater.Triggered(InputKey::Y)))
        {
            _penDown = false;
            _logResult = nullptr;
            if (!_enterMinutes) {
                _enterMinutes = true;
                _extraMinutes = 0;
            } else if (_inputRepeater.Triggered(InputKey::B) || _inputRepeater.Triggered(InputKey::Start)) {
                _enterMinutes = false;
            } else if (_inputRepeater.Triggered(InputKey::A) && _extraMinutes > 0) {
                const auto& item = items[_selectedIdx];
                const bool saved = AddProfileMinutes(ViewerRequest::GetTargetPath(), item.id, item.playMinutes,
                                                     static_cast<u32>(_extraMinutes));
                _enterMinutes = false;
                _logResult = saved ? "Time saved for this player" : "Time unchanged. Check this profile.";
                LoadStats();
            } else {
                int delta = 0;
                if (_inputRepeater.Triggered(InputKey::DpadUp)) delta = 1;
                if (_inputRepeater.Triggered(InputKey::DpadDown)) delta = -1;
                if (_inputRepeater.Triggered(InputKey::DpadRight)) delta = 10;
                if (_inputRepeater.Triggered(InputKey::DpadLeft)) delta = -10;
                if (!delta) continue;
                _extraMinutes = std::clamp(_extraMinutes + delta, 0, 1440);
            }
            RenderTopScreen();
            RenderBottomScreen();
            display.Present(_topBackBuf.get(), _bottomBackBuf.get());
            continue;
        }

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

        // The tab may have changed on this frame. Recent excludes undated games.
        count = static_cast<int>(ActiveItems().size());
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
                if (rankingTab.Hit(pt.x))
                {
                    SwitchTab(0);
                    redraw = true;
                }
                else if (recentTab.Hit(pt.x))
                {
                    SwitchTab(1);
                    redraw = true;
                }
                else if (exitTab.Hit(pt.x))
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
            _logResult = nullptr;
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
