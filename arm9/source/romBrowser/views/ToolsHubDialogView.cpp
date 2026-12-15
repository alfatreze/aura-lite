#include "common.h"
#include <algorithm>
#include <string.h>
#include <nds/arm9/cache.h>
#include <libtwl/dma/dmaNitro.h>
#include "core/mini-printf.h"
#include "core/math/ColorConverter.h"
#include "core/math/RgbMixer.h"
#include "gui/GraphicsContext.h"
#include "gui/IVramManager.h"
#include "gui/OamBuilder.h"
#include "gui/OamManager.h"
#include "gui/PaletteManager.h"
#include "gui/RoundedPillTiles.h"
#include "gui/VramContext.h"
#include "gui/palette/DirectPalette.h"
#include "gui/palette/GradientPalette.h"
#include "gui/input/InputProvider.h"
#include "themes/IFontRepository.h"
#include "themes/material/MaterialColorScheme.h"
#include "bgm/UiSoundService.h"
#include "systemIpc.h"
#include "../viewModels/RomBrowserViewModel.h"
#include "ToolsHubDialogView.h"

namespace
{
    struct ToolTileLayout
    {
        u8 x;
        u8 y;
        u8 w;
        u8 h;
    };

    // Crisp 3x2 grid inside BottomSheet (y = +34..+148)
    constexpr ToolTileLayout TILE_LAYOUTS[6] = {
        {  12, 34, 74, 52 },
        {  91, 34, 74, 52 },
        { 170, 34, 74, 52 },
        {  12, 92, 74, 52 },
        {  91, 92, 74, 52 },
        { 170, 92, 74, 52 },
    };

    void setToolPx(u8* tiles, int x, int y, u8 val)
    {
        if (x < 0 || x >= 16 || y < 0 || y >= 16)
            return;
        int tx = x >> 3;
        int ty = y >> 3;
        int lx = x & 7;
        int ly = y & 7;
        int idx = (ty * 2 + tx) * 32 + ly * 4 + (lx >> 1);
        if (lx & 1)
            tiles[idx] = static_cast<u8>((tiles[idx] & 0x0F) | ((val & 0x0F) << 4));
        else
            tiles[idx] = static_cast<u8>((tiles[idx] & 0xF0) | (val & 0x0F));
    }

    void buildBitmap16(u8* tiles, const char* const rows[16])
    {
        memset(tiles, 0, 128);
        for (int y = 0; y < 16; ++y)
            for (int x = 0; x < 16; ++x)
            {
                char c = rows[y][x];
                if (c == '1') setToolPx(tiles, x, y, 15);
                else if (c == '2') setToolPx(tiles, x, y, 10);
            }
    }

    // 0: Game Notes (sketchpad + pencil)
    constexpr const char* kIconNotes[16] = {
        "................",
        "...111111111....",
        "...1.......1....",
        "...1.22222.1....",
        "...1.......11...",
        "...1.22222.121..",
        "...1.......1.21.",
        "...1.222..1...1.",
        "...1.....1......",
        "...1....11......",
        "...1...12.......",
        "...111111111....",
        "................",
        "................",
        "................",
        "................",
    };

    // 1: Activity Log (3 rounded rising bars)
    constexpr const char* kIconActivity[16] = {
        "................",
        ".......111......",
        ".......111......",
        ".......111..222.",
        ".......111..222.",
        "..222..111..222.",
        "..222..111..222.",
        "..222..111..222.",
        "..222..111..222.",
        "..222..111..222.",
        "..222..111..222.",
        ".11111111111111.",
        "................",
        "................",
        "................",
        "................",
    };

    // 2: Surprise Me (4-point starburst + sparkle)
    constexpr const char* kIconSurprise[16] = {
        ".......1........",
        ".......1........",
        "......111.......",
        "......111....2..",
        ".....11111..222.",
        "...111111111.2..",
        ".1111111111111..",
        "...111111111....",
        ".....11111......",
        "..2...111.......",
        ".222..111.......",
        "..2....1........",
        ".......1........",
        "................",
        "................",
        "................",
    };

    // 3: Kiosk Lock (padlock shackle + body)
    constexpr const char* kIconLock[16] = {
        "................",
        ".....111111.....",
        "....11....11....",
        "....1......1....",
        "....1......1....",
        "....1......1....",
        "..111111111111..",
        "..111112211111..",
        "..111122221111..",
        "..111112211111..",
        "..111112211111..",
        "..111111111111..",
        "................",
        "................",
        "................",
        "................",
    };

    // 4: Hydra Switcher (three-headed sprout trident)
    constexpr const char* kIconHydra[16] = {
        ".......11.......",
        "..22...11...22..",
        "..222..11..222..",
        "...222.11.222...",
        "....22.11.22....",
        ".....111111.....",
        ".......11.......",
        ".......11.......",
        ".......11.......",
        ".......11.......",
        "......1111......",
        "....11111111....",
        "................",
        "................",
        "................",
        "................",
    };

    // 5: Brightness (sun rays + glowing core)
    constexpr const char* kIconSun[16] = {
        ".......1........",
        "..2....1....2...",
        "...2..111..2....",
        ".....11111......",
        "....1111111.....",
        "...111111111....",
        "11.111111111.11.",
        "...111111111....",
        "....1111111.....",
        ".....11111......",
        "...2..111..2....",
        "..2....1....2...",
        ".......1........",
        "................",
        "................",
        "................",
    };
}

ToolsHubDialogView::ToolsHubDialogView(
    IRomBrowserController* controller,
    const MaterialColorScheme* materialColorScheme,
    const IFontRepository* fontRepository)
    : _controller(controller)
    , _materialColorScheme(materialColorScheme)
    , _titleLabel(Label2DView::CreateShared(156, 16, 24, fontRepository->GetFont(FontType::Medium11)))
    , _hintLabel(Label2DView::CreateShared(88, 16, 16, fontRepository->GetFont(FontType::Medium7_5)))
{
    _brightness = sys_getBacklightLevel(&_maxBrightness);

    _titleLabel->SetText("Utilities Hub");
    _hintLabel->SetHorizontalAlignment(Alignment::End);
    _hintLabel->SetText("B: Close");
    AddChildTail(_titleLabel.GetPointer());
    AddChildTail(_hintLabel.GetPointer());

    for (int i = 0; i < TILE_COUNT; ++i)
    {
        auto lbl = Label2DView::CreateShared(TILE_LAYOUTS[i].w - 4, 14, 18, fontRepository->GetFont(FontType::Medium7_5));
        lbl->SetHorizontalAlignment(Alignment::Center);
        _tileLabels[i] = std::move(lbl);
        AddChildTail(_tileLabels[i].GetPointer());

        auto sub = Label2DView::CreateShared(TILE_LAYOUTS[i].w - 4, 12, 16, fontRepository->GetFont(FontType::Medium7_5));
        sub->SetHorizontalAlignment(Alignment::Center);
        _tileSubLabels[i] = std::move(sub);
        AddChildTail(_tileSubLabels[i].GetPointer());
    }

    RefreshTileTexts();
}

void ToolsHubDialogView::RefreshTileTexts()
{
    const auto& s = _controller->GetAppSettings();
    _tileLabels[0]->SetText("Game Notes");
    _tileSubLabels[0]->SetText("16-page pad");

    _tileLabels[1]->SetText("Activity Log");
    _tileSubLabels[1]->SetText("14d & ranks");

    _tileLabels[2]->SetText("Surprise Me");
    _tileSubLabels[2]->SetText("Random pick");

    _tileLabels[3]->SetText("Kiosk Lock");
    _tileSubLabels[3]->SetText(s.kioskMode ? "Locked (ON)" : "Unlocked");

    _tileLabels[4]->SetText("Hydra Boot");
    _tileSubLabels[4]->SetText(_controller->HasMultiShellSwitcher() ? "Menu switcher" : "Not installed");

    _tileLabels[5]->SetText("Brightness");
    char bStr[16];
    mini_snprintf(bStr, sizeof(bStr), "Level %u/%u", _brightness + 1, _maxBrightness + 1);
    _tileSubLabels[5]->SetText(bStr);
}

void ToolsHubDialogView::InitVram(const VramContext& vramContext)
{
    BottomSheetView::InitVram(vramContext);
    const auto objVramManager = vramContext.GetObjVramManager();
    if (!objVramManager)
        return;

    const char* const* kBitmaps[TILE_COUNT] = {
        kIconNotes, kIconActivity, kIconSurprise, kIconLock, kIconHydra, kIconSun
    };
    alignas(32) u8 buf[128];
    for (int i = 0; i < TILE_COUNT; ++i)
    {
        buildBitmap16(buf, kBitmaps[i]);
        u32 off = objVramManager->Alloc(sizeof(buf));
        CopyCpu32ToVram(buf, objVramManager->GetVramAddress(off), sizeof(buf));
        _iconVramOffsets[i] = off;
    }

    alignas(32) u32 capBuf[RoundedPillTiles::TILE32x16_BYTES / 4];
    alignas(32) u32 midBuf[RoundedPillTiles::TILE32x16_BYTES / 4];
    alignas(32) u32 unusedKey[RoundedPillTiles::TILE32x16_BYTES / 4];
    RoundedPillTiles::BuildSmallPill16(capBuf, midBuf, unusedKey);
    _pillCapVram = objVramManager->Alloc(RoundedPillTiles::TILE32x16_BYTES);
    _pillMidVram = objVramManager->Alloc(RoundedPillTiles::TILE32x16_BYTES);
    CopyCpu32ToVram(capBuf, objVramManager->GetVramAddress(_pillCapVram), RoundedPillTiles::TILE32x16_BYTES);
    CopyCpu32ToVram(midBuf, objVramManager->GetVramAddress(_pillMidVram), RoundedPillTiles::TILE32x16_BYTES);
}

Rectangle ToolsHubDialogView::GetTileRect(int idx) const
{
    const auto& l = TILE_LAYOUTS[idx];
    return Rectangle(_position.x + l.x, _position.y + l.y, l.w, l.h);
}

int ToolsHubDialogView::HitTestTile(const Point& p) const
{
    for (int i = 0; i < TILE_COUNT; ++i)
    {
        if (GetTileRect(i).Contains(p))
            return i;
    }
    return -1;
}

void ToolsHubDialogView::ActivateTile(int idx)
{
    switch (idx)
    {
        case 0:
        {
            const FileInfo* ctx = nullptr;
            const auto& vm = _controller->GetRomBrowserViewModel();
            if (vm.IsValid())
            {
                int sel = vm->GetSelectedItem();
                if (sel >= 0 && (u32)sel < vm->GetFileInfoManager().GetItemCount())
                {
                    const auto& item = vm->GetFileInfoManager().GetItem(sel);
                    if (item.GetFileType()->GetClassification() != FileTypeClassification::Folder)
                        ctx = &item;
                }
            }
            Close();
            _controller->OpenGameNotes(ctx);
            break;
        }
        case 1:
            Close();
            _controller->OpenActivityLog();
            break;
        case 2:
            Close();
            if (_randomCb)
                _randomCb(_randomArg);
            break;
        case 3:
        {
            auto& s = _controller->GetMutableAppSettings();
            s.kioskMode = !s.kioskMode;
            _controller->SaveSettingsAsync();
            _controller->ShowToast(s.kioskMode ? "Kiosk ON (L+R+START)" : "Kiosk Lock: OFF");
            gUiSoundService.Play(UiSound::FavoriteToggle);
            RefreshTileTexts();
            break;
        }
        case 4:
            Close();
            _controller->LaunchMultiShellSwitcher();
            break;
        case 5:
        {
            _brightness = sys_cycleBacklightLevel(&_maxBrightness);
            char msg[24];
            mini_snprintf(msg, sizeof(msg), "Brightness %u/%u", _brightness + 1, _maxBrightness + 1);
            _controller->ShowToast(msg);
            gUiSoundService.Play(UiSound::ScrollTick);
            RefreshTileTexts();
            break;
        }
        default:
            break;
    }
}

void ToolsHubDialogView::Update()
{
    BottomSheetView::Update();
    _titleLabel->SetPosition(_position.x + 14, _position.y + 10);
    _hintLabel->SetPosition(_position.x + 154, _position.y + 12);
    for (int i = 0; i < TILE_COUNT; ++i)
    {
        const auto& l = TILE_LAYOUTS[i];
        _tileLabels[i]->SetPosition(_position.x + l.x + 2, _position.y + l.y + 22);
        _tileSubLabels[i]->SetPosition(_position.x + l.x + 2, _position.y + l.y + 35);
    }
    ViewContainer::Update();
}

void ToolsHubDialogView::Draw(GraphicsContext& graphicsContext)
{
    graphicsContext.SetClipArea(GetBounds());
    u32 oldPrio = graphicsContext.SetPriority(1);

    auto sheetBg = _materialColorScheme->GetColor(md::sys::color::surfaceContainerLow);
    auto baseTileBg = RgbMixer::Lerp(sheetBg, _materialColorScheme->onSurface, 6, 100);
    auto hiTileBg = RgbMixer::Lerp(sheetBg, _materialColorScheme->primary, 24, 100);

    _titleLabel->SetBackgroundColor(sheetBg);
    _titleLabel->SetForegroundColor(_materialColorScheme->onSurface);
    _hintLabel->SetBackgroundColor(sheetBg);
    _hintLabel->SetForegroundColor(_materialColorScheme->primary);

    for (int i = 0; i < TILE_COUNT; ++i)
    {
        bool hi = (i == _focusedIdx || i == _pressedIdx);
        auto tBg = hi ? hiTileBg : baseTileBg;
        const auto& l = TILE_LAYOUTS[i];
        int tx = _position.x + l.x;
        int ty = _position.y + l.y;

        if (_pillCapVram != 0)
        {
            u32 palRow = graphicsContext.GetPaletteManager().AllocRow(
                GradientPalette(tBg, tBg), ty + 2, ty + 50);
            RoundedPillTiles::DrawPill32x16(graphicsContext, tx, ty + 2, l.w, _pillCapVram, _pillMidVram, palRow);
            RoundedPillTiles::DrawPill32x16(graphicsContext, tx, ty + 18, l.w, _pillCapVram, _pillMidVram, palRow);
            RoundedPillTiles::DrawPill32x16(graphicsContext, tx, ty + 34, l.w, _pillCapVram, _pillMidVram, palRow);
        }

        if (_iconVramOffsets[i] != 0)
        {
            auto iconCol = hi ? _materialColorScheme->primary : _materialColorScheme->onSurface;
            u32 iconPal = graphicsContext.GetPaletteManager().AllocRow(
                GradientPalette(tBg, iconCol), ty + 4, ty + 22);
            auto* oam = graphicsContext.GetOamManager().AllocOams(1);
            OamBuilder::OamWithSize<16, 16>(tx + (l.w - 16) / 2, ty + 5, _iconVramOffsets[i] >> 7)
                .WithPalette16(iconPal)
                .WithPriority(graphicsContext.GetPriority())
                .Build(oam[0]);
        }

        _tileLabels[i]->SetBackgroundColor(tBg);
        _tileLabels[i]->SetForegroundColor(hi ? _materialColorScheme->primary : _materialColorScheme->onSurface);
        _tileSubLabels[i]->SetBackgroundColor(tBg);
        _tileSubLabels[i]->SetForegroundColor(_materialColorScheme->onSurfaceVariant);
    }

    BottomSheetView::Draw(graphicsContext);
    graphicsContext.SetPriority(oldPrio);
    graphicsContext.ResetClipArea();
}

bool ToolsHubDialogView::HandleInput(const InputProvider& inputProvider, FocusManager& focusManager)
{
    (void)focusManager;
    if (inputProvider.Triggered(InputKey::B | InputKey::Start))
    {
        gUiSoundService.Play(UiSound::Cancel);
        Close();
        return true;
    }
    if (inputProvider.Triggered(InputKey::A))
    {
        ActivateTile(_focusedIdx);
        return true;
    }
    return false;
}

SharedPtr<View> ToolsHubDialogView::MoveFocus(const SharedPtr<View>& currentFocus,
    FocusMoveDirection direction, View* source)
{
    (void)currentFocus;
    (void)source;
    int col = _focusedIdx % 3;
    int row = _focusedIdx / 3;
    if (direction == FocusMoveDirection::Left)
        col = (col + 2) % 3;
    else if (direction == FocusMoveDirection::Right)
        col = (col + 1) % 3;
    else if (direction == FocusMoveDirection::Up || direction == FocusMoveDirection::Down)
        row = 1 - row;
    else
        return nullptr;

    _focusedIdx = row * 3 + col;
    gUiSoundService.Play(UiSound::ScrollTick);
    return _tileLabels[_focusedIdx];
}

void ToolsHubDialogView::HandlePenDown(const Point& touchPoint, FocusManager& focusManager)
{
    BottomSheetView::HandlePenDown(touchPoint, focusManager);
    _pressedIdx = HitTestTile(touchPoint);
    if (_pressedIdx >= 0)
    {
        _focusedIdx = _pressedIdx;
        focusManager.Focus(_tileLabels[_focusedIdx]);
    }
}

void ToolsHubDialogView::HandlePenMove(const Point& touchPoint, FocusManager& focusManager)
{
    BottomSheetView::HandlePenMove(touchPoint, focusManager);
    if (_pressedIdx >= 0 && HitTestTile(touchPoint) != _pressedIdx)
        _pressedIdx = -1;
}

void ToolsHubDialogView::HandlePenUp(const Point& lastTouchPoint, FocusManager& focusManager)
{
    int hit = HitTestTile(lastTouchPoint);
    if (_pressedIdx >= 0 && hit == _pressedIdx)
        ActivateTile(hit);
    _pressedIdx = -1;
    BottomSheetView::HandlePenUp(lastTouchPoint, focusManager);
}

void ToolsHubDialogView::Close()
{
    _controller->HideToolsHub();
}
