#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>
#include "core/math/Rectangle.h"
#include "core/mini-printf.h"
#include "core/StringUtil.h"
#include "gui/font/nitroFont2.h"
#include "gui/input/InputKey.h"
#include "services/settings/IAppSettingsService.h"
#include "viewer/BitmapCanvas.h"

struct TestSettings : IAppSettingsService
{
    AppSettings settings;
    AppSettings& GetAppSettings() override { return settings; }
    const AppSettings& GetAppSettings() const override { return settings; }
    void Lock() const override {}
    void Unlock() const override {}
    void Save() const override {}
};

void DC_FlushRange(void*, size_t) {}
enum class UiSound { ScrollTick, Cancel };
struct Sounds { void Play(UiSound) {} } gUiSoundService;

struct InputProvider
{
    InputKey key;
    Point touch{0, 0};
    InputKey previous = InputKey::None;
    bool Triggered(InputKey keys) const { return (key & ~previous & keys) != InputKey::None; }
    bool Current(InputKey keys) const { return (key & keys) != InputKey::None; }
    bool Released(InputKey keys) const { return (previous & ~key & keys) != InputKey::None; }
    bool GetCurrentTouchPoint(Point& pt) const { pt = touch; return Current(InputKey::Touch); }
};

struct Label
{
    Point position{0, 0};
    std::string text;
    Label* operator->() { return this; }
    void SetText(const char* value) { text = value; }
    void SetPosition(int x, int y) { position = Point(x, y); }
};

struct FocusManager { void Focus(const Label&) {} };

struct Model
{
    const char* name = "Owner";
    std::string submitted;
    int opened = 0;
    int GetProfileCount() { return 2; }
    bool NextProfileRequiresPin() { return true; }
    const char* GetNextProfileName() { return "Player"; }
    const char* GetNextProfileUid() { return "A0000002"; }
    void SwitchProfileWithPin(const char* uid, const char* attempt)
    {
        assert(std::string(uid) == GetNextProfileUid());
        submitted = attempt;
    }
    void GotoSettingsScreen() { ++opened; }
    void ShowToast(const char*) {}
    void CycleProfile() { assert(false); }
    void Close() { assert(false); }
    void CycleThemeShuffle() {}
    void CycleAccentPreset() {}
    void CycleDarkModeOverride() {}
    void CycleGridZoom() {}
    void CycleBackdropFx() {}
    void ToggleGiftWrapMode() {}
    void ToggleCleanFilenames() {}
    void ToggleUiSounds() {}
    void ToggleBgm() {}
};

struct BottomSheetView
{
    Point _position{0,32};
    Model model;
    Model* _viewModel = &model;
    Label _titleLabel, _themesPillLabel, _layoutLabel, _sortingLabel;
    std::array<Label, 10> _chipLabels;
    struct Portrait { bool Ready() const { return true; } } _portrait;
    u16 portraitTile{};
    u16* _portraitVram = &portraitTile;
    void HandlePenDown(Point, FocusManager&) {}
    void HandlePenMove(Point, FocusManager&) {}
    void HandlePenUp(Point, FocusManager&) {}
};

#include "native.inc"

static void snapshot(ActivityLogProcess& log, const char* path)
{
    log.BuildPalette();
    log.ClampSelectionAndScroll();
    log.RenderTopScreen();
    log.RenderBottomScreen();
    FILE* file = std::fopen(path, "wb");
    assert(file);
    for (auto* screen : {log._topBackBuf.get(), log._bottomBackBuf.get()})
        for (int i = 0; i < 256 * 192; ++i)
        {
            assert(screen[i] & 0x8000);
            for (int shift : {0, 5, 10})
                std::fputc(((screen[i] >> shift) & 31) * 255 / 31, file);
        }
    assert(std::fclose(file) == 0);
}

static void activityScreens()
{
    for (int x = 0; x < 256; ++x)
    {
        assert(rankingTab.Hit(x) + recentTab.Hit(x) + exitTab.Hit(x) <= 1);
        for (auto tab : {rankingTab, recentTab, exitTab})
            if (x >= tab.x && x < tab.x + tab.width) assert(tab.Hit(x));
    }

    TestLog log;
    log._topBackBuf = std::make_unique<u16[]>(256 * 192);
    log._bottomBackBuf = std::make_unique<u16[]>(256 * 192);
    auto& settings = log._appSettingsService.settings;
    settings.darkModeOverride = 1;
    settings.accentPreset = 2;
    snapshot(log, "empty.rgb");
    log._activityError = true;
    snapshot(log, "recovery.rgb");
    log._activityError = false;

    const char* names[] = {"A Very Long Game Name With Many Extra Characters",
        "Pocket Garden", "Skylight", "Emerald Lake", "Cloud City", "Solar Loop",
        "Chroma", "Tiny Isles", "North Star", "Midnight Express"};
    for (auto name : names)
    {
        ActivityLogProcess::StatItem game{};
        StringUtil::Copy(game.title, name, sizeof(game.title));
        game.playCount = 100 - 10 * log._rankingItems.size();
        game.playMinutes = 240;
        game.localLaunch = true;
        game.lastPlayedDate = AppSettings::PackDate(2025, 2, 1 + log._rankingItems.size());
        log._totalPlays += game.playCount;
        log._rankingItems.push_back(game);
    }
    log._recentItems.assign(log._rankingItems.rbegin(), log._rankingItems.rend());
    log._favoritesCount = 3;
    for (int i = 0; i < 14; ++i)
        log._dayCounts[i] = (5 * i) % 12;
    log._maxDayCount = 11;
    settings.darkModeOverride = 2;
    settings.accentPreset = 3;
    snapshot(log, "ranking.rgb");
    log._selectedIdx = 5;
    assert(log.frame({InputKey::Touch, {88, 10}}));
    assert(log._tab == 1 && log._selectedIdx == 0 && log._scrollRow == 0);
    log.frame({InputKey::Touch, {120, 160}});
    assert(log.frame({InputKey::Touch, {120, 72}, InputKey::Touch}));
    log.frame({InputKey::None, {}, InputKey::Touch});
    assert(log._selectedIdx == 0 && log._scrollRow == 3); // Drag must not select.
    log.frame({InputKey::Touch, {120, 183}});
    assert(log.frame({InputKey::None, {}, InputKey::Touch}));
    settings.darkModeOverride = 1;
    settings.accentPreset = 1;
    snapshot(log, "recent.rgb");
    assert(log._selectedIdx == 9 && log._scrollRow == 3);
    log._enterMinutes = true;
    log._extraMinutes = 1440;
    snapshot(log, "minutes.rgb");
    log._enterMinutes = false;
    log.SwitchTab(0);
    log._totalPlays = log._rankingItems[0].playCount = UINT32_MAX;
    log._dayCounts[13] = log._maxDayCount = UINT16_MAX;
    snapshot(log, "large-counts.rgb");

    log._recentItems.resize(3);
    log.SwitchTab(1);
    assert(log.frame({InputKey::L | InputKey::DpadUp}));
    assert(log._tab == 0 && log._selectedIdx == 9); // Wrap using the new list size.
    log.frame({InputKey::Touch, {204, 10}});
    assert(log._exit);
}

// Expand the on-disk DS offsets into host-width pointers for the actual NFT2 renderer.
struct Font
{
    std::vector<u8> bytes;
    nft2_header_t header{};

    explicit Font(const char* path)
    {
        std::ifstream file(path, std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(file), {});
        u32 words[5];
        assert(bytes.size() >= sizeof(words));
        std::memcpy(words, bytes.data(), sizeof(words));
        assert(words[0] == NFT2_SIGNATURE && words[1] < words[2] && words[2] < words[3] && words[3] < bytes.size());
        header.signature = words[0];
        header.glyphInfoPtr = reinterpret_cast<const nft2_glyph_t*>(bytes.data() + words[1]);
        header.charMapPtr = reinterpret_cast<const nft2_char_map_entry_t*>(bytes.data() + words[2]);
        header.glyphDataPtr = bytes.data() + words[3];
        header.ascend = bytes[16];
        header.descend = bytes[17];
        header.glyphCount = words[4] >> 16;
    }
};

// A contact sheet of label tiles only. This intentionally omits hardware sprite composition.
static void captureLabels(const DisplaySettingsBottomSheetView& sheet, FILE* file)
{
    static const Font title("../../../arm9/data/NotoSansJP-Medium-11.nft2");
    static const Font small("../../../arm9/data/NotoSansJP-Medium-7_5.nft2");
    u8 row[32][256]{};
    auto draw = [&](const Label& label, const Font& font, u32 width, bool center, bool ellipsis)
    {
        u8 tiles[64 * 16 / 2]{};
        assert(width <= 64);
        char16_t text[64]{};
        StringUtil::Copy(text, label.text.c_str(), 64);
        nft2_string_render_params_t params{0, 0, width, 16, 0, false};
        if (ellipsis)
            nft2_renderStringEllipsis(&font.header, text, tiles, 64, &params, u" ... ");
        else
            nft2_renderString(&font.header, text, tiles, 64, &params);
        assert(params.textWidth <= width);
        int dx = label.position.x - sheet._position.x + (center ? (width - params.textWidth) / 2 : 0);
        int dy = label.position.y - sheet._position.y;
        for (u32 y = 0; y < 16; ++y)
            for (u32 x = 0; x < width; ++x)
            {
                u32 tile = (x / 32) * 8 + (y / 8) * 4 + (x / 8) % 4;
                u8 pair = tiles[32 * tile + (y % 8) * 4 + (x % 8) / 2];
                row[dy + y][dx + x] = ((pair >> ((x % 2) * 4)) & 15) * 17;
            }
    };
    draw(sheet._titleLabel, title, 52, false, false);
    draw(sheet._themesPillLabel, small, THEMES_BTN_W - 8, true, false);
    draw(sheet._chipLabels[sheet.PROFILE_CHIP_IDX], small, CHIP_LAYOUTS[sheet.PROFILE_CHIP_IDX].w - 10, false, true);
    for (auto& line : row)
        for (auto value : line)
            for (int c = 0; c < 3; ++c) std::fputc(value, file);
}

static void profileInput()
{
    DisplaySettingsBottomSheetView sheet;
    FocusManager focus;
    sheet.UpdateLabels();
    auto cancel = sheet.GetThemesButtonRect();
    auto profile = sheet.GetChipRect(sheet.PROFILE_CHIP_IDX);
    for (int i = 0; i < sheet.CHIP_COUNT; ++i)
    {
        auto chip = sheet.GetChipRect(i);
        assert(Rectangle(0,0,256,192).Contains(chip) && !chip.OverlapsWith(cancel));
        assert(chip.Contains(sheet._chipLabels[i].position));
        for (int y = chip.GetTop(); y < chip.GetBottom(); ++y)
            for (int x = chip.GetLeft(); x < chip.GetRight(); ++x)
                assert(sheet.HitTestChip(Point(x,y)) == i);
    }
    auto tap = [&](Point p) { sheet.HandlePenDown(p, focus); sheet.HandlePenUp(p, focus); };
    auto key = [&](InputKey k) { assert(sheet.HandleInput({k}, focus)); };
    auto& mask = sheet._chipLabels[sheet.PROFILE_CHIP_IDX].text;
    FILE* labels = std::fopen("profile-labels.rgb", "wb");
    assert(labels);
    sheet.model.name = "Alexandra Explorer";
    sheet.RefreshChipTexts(true);
    captureLabels(sheet, labels);
    sheet.model.name = "Owner";
    Point portrait(PORTRAIT_X + 16, sheet._position.y + PORTRAIT_Y + 16);
    assert(sheet.HitTestChip(portrait) == sheet.PROFILE_CHIP_IDX);
    tap(portrait);
    assert(sheet.HitTestChip(portrait) == -1);
    assert(sheet._titleLabel.text == "4 keys" && sheet._themesPillLabel.text == "Cancel");
    assert(mask == "PIN: ____");
    captureLabels(sheet, labels);
    key(InputKey::A);
    assert(mask == "PIN: *___");
    captureLabels(sheet, labels);
    key(InputKey::DpadUp);
    assert(mask == "PIN: **__");
    captureLabels(sheet, labels);
    sheet.HandlePenDown(cancel.GetCenter(), focus);
    sheet.HandlePenMove(profile.GetCenter(), focus);
    sheet.HandlePenUp(cancel.GetCenter(), focus);
    assert(mask == "PIN: **__");
    tap(cancel.GetTopLeft());
    assert(!sheet._pinEntryActive && !sheet._pinAttemptLen && mask == "Owner");
    assert(sheet.model.opened == 0 && sheet.model.submitted.empty());
    tap(cancel.GetCenter());
    assert(sheet.model.opened == 1);
    for (InputKey escape : {InputKey::Select, InputKey::Start})
    {
        tap(profile.GetCenter());
        key(InputKey::X);
        key(escape);
        assert(!sheet._pinEntryActive && mask == "Owner" && sheet.model.submitted.empty());
    }
    tap(profile.GetCenter());
    key(InputKey::Y);
    key(InputKey::DpadLeft);
    key(InputKey::B);
    assert(mask == "PIN: ***_");
    captureLabels(sheet, labels);
    key(InputKey::X);
    captureLabels(sheet, labels);
    assert(std::fclose(labels) == 0);
    assert(sheet.model.submitted == "YLBX" && mask == "Owner" && !sheet._pinEntryActive);
}

int main()
{
    profileInput();
    activityScreens();
}
