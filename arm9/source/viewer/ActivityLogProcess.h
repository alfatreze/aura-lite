#pragma once
#include <memory>
#include <string>
#include <vector>
#include "gui/input/InputRepeater.h"
#include "gui/input/PadInputSource.h"
#include "gui/input/SampledInputProvider.h"
#include "gui/input/TouchInputSource.h"
#include "services/process/IProcess.h"
#include "services/settings/IAppSettingsService.h"

/// @brief Nintendo 3DS Activity Log-inspired dual-screen statistics viewer
///        featuring KPI totals, a 14-day daily launch bar chart, and Most Played / Recent rankings.
class alignas(32) ActivityLogProcess : public IProcess
{
public:
    explicit ActivityLogProcess(IAppSettingsService& appSettingsService);

    void Run() override;
    void Exit() override;

private:
    static constexpr int BAR_H = 23;
    static constexpr int ROW_H = 24;
    static constexpr int VISIBLE_ROWS = 7;

    struct StatItem
    {
        char title[48];
        std::string id;
        bool localLaunch;
        u32 playCount;
        u32 playMinutes;
        u16 firstPlayedDate;
        u16 lastPlayedDate;
    };

    struct Palette
    {
        bool darkMode;
        u8 accR;
        u8 accG;
        u8 accB;
        u16 bg;
        u16 glass;
        u16 cardBg;
        u16 selBg;
        u16 border;
        u16 text;
        u16 muted;
        u16 accent;
        u16 onAccent;
        u16 track;
        u16 gold;
        u16 silver;
        u16 bronze;
    };

    IAppSettingsService& _appSettingsService;
    PadInputSource _keyInputSource;
    TouchInputSource _touchInputSource;
    SampledInputProvider _inputProvider;
    InputRepeater _inputRepeater;

    std::unique_ptr<u16[]> _topBackBuf;
    std::unique_ptr<u16[]> _bottomBackBuf;

    Palette _pal { };
    std::vector<StatItem> _rankingItems;
    std::vector<StatItem> _recentItems;
    u16 _dayCounts[14] { };
    u16 _dayPacked[14] { };
    u32 _totalPlays = 0;
    u32 _favoritesCount = 0;
    u16 _maxDayCount = 0;
    bool _activityError = false;
    bool _enterMinutes = false;
    int _extraMinutes = 0;
    const char* _logResult = nullptr;

    int _tab = 0; // 0 = Ranking, 1 = Recent
    int _selectedIdx = 0;
    int _scrollRow = 0;
    bool _penDown = false;
    bool _dragged = false;
    int _penStartY = 0;
    int _penLastY = 0;
    int _dragAccum = 0;
    volatile bool _exit = false;

    void BuildPalette();
    void LoadStats();
    const std::vector<StatItem>& ActiveItems() const { return _tab == 0 ? _rankingItems : _recentItems; }
    void SwitchTab(int tab);
    void ClampSelectionAndScroll();
    void RenderTopScreen();
    void RenderBottomScreen();
};
