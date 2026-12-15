#include "common.h"
#include <algorithm>
#include <string.h>
#include <libtwl/dma/dmaNitro.h>
#include "core/mini-printf.h"
#include "core/StringUtil.h"
#include "core/math/RgbMixer.h"
#include "gui/GraphicsContext.h"
#include "gui/IVramManager.h"
#include "gui/OamBuilder.h"
#include "gui/RoundedPillTiles.h"
#include "gui/VramContext.h"
#include "gui/palette/GradientPalette.h"
#include "gui/input/InputProvider.h"
#include "themes/IFontRepository.h"
#include "themes/material/MaterialColorScheme.h"
#include "romBrowser/viewModels/RomBrowserViewModel.h"
#include "bgm/UiSoundService.h"
#include "SearchKeyboardDialogView.h"

namespace
{
    struct KeyDef
    {
        const char* label;
        char ch; // ' ' = space, '\b' = backspace
        u8 row;
        u8 x;
        u8 w;
    };

    // Staggered QWERTY laid across 256 px width with >= 10 px vertical gaps
    constexpr KeyDef KEYS[28] =
    {
        // Row 0 (10 keys, y = +46, x = 14 + i*23, w = 21)
        { "Q", 'Q', 0,  14, 21 }, { "W", 'W', 0,  37, 21 }, { "E", 'E', 0,  60, 21 }, { "R", 'R', 0,  83, 21 }, { "T", 'T', 0, 106, 21 },
        { "Y", 'Y', 0, 129, 21 }, { "U", 'U', 0, 152, 21 }, { "I", 'I', 0, 175, 21 }, { "O", 'O', 0, 198, 21 }, { "P", 'P', 0, 221, 21 },
        // Row 1 (9 keys, y = +74, x = 25 + i*23, w = 21)
        { "A", 'A', 1,  25, 21 }, { "S", 'S', 1,  48, 21 }, { "D", 'D', 1,  71, 21 }, { "F", 'F', 1,  94, 21 }, { "G", 'G', 1, 117, 21 },
        { "H", 'H', 1, 140, 21 }, { "J", 'J', 1, 163, 21 }, { "K", 'K', 1, 186, 21 }, { "L", 'L', 1, 209, 21 },
        // Row 2 (7 letters + SPC + DEL, y = +102)
        { "Z", 'Z', 2,  14, 21 }, { "X", 'X', 2,  37, 21 }, { "C", 'C', 2,  60, 21 }, { "V", 'V', 2,  83, 21 }, { "B", 'B', 2, 106, 21 },
        { "N", 'N', 2, 129, 21 }, { "M", 'M', 2, 152, 21 }, { "_", ' ', 2, 175, 32 }, { "<", '\b', 2, 210, 32 }
    };

    constexpr int ROW_Y[3] = { 48, 76, 104 };
    constexpr int HIT_CLEAR = 100;
    constexpr int HIT_DONE = 101;
    constexpr int HIT_MODE = 102;
    constexpr const char* NUM_ROW_LABELS[10] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "0" };
    constexpr char NUM_ROW_CHARS[10] = { '1', '2', '3', '4', '5', '6', '7', '8', '9', '0' };
}

SearchKeyboardDialogView::SearchKeyboardDialogView(IRomBrowserController* controller,
    const MaterialColorScheme* materialColorScheme, const IFontRepository* fontRepository)
    : _controller(controller)
    , _materialColorScheme(materialColorScheme)
    , _queryLabel(Label2DView::CreateShared(124, 16, 48, fontRepository->GetFont(FontType::Medium11)))
    , _modeLabel(Label2DView::CreateShared(32, 16, 8, fontRepository->GetFont(FontType::Medium10)))
    , _clearLabel(Label2DView::CreateShared(36, 16, 12, fontRepository->GetFont(FontType::Medium10)))
    , _doneLabel(Label2DView::CreateShared(32, 16, 12, fontRepository->GetFont(FontType::Medium10)))
    , _hintLabel(Label2DView::CreateShared(236, 12, 48, fontRepository->GetFont(FontType::Medium7_5)))
{
    StringUtil::Copy(_query, controller ? controller->GetSearchQuery() : "", sizeof(_query));
    _queryLabel->SetEllipsisStyle(LabelView::EllipsisStyle::Ellipsis);
    _modeLabel->SetHorizontalAlignment(Alignment::Center);
    _modeLabel->SetText(u"123");
    _clearLabel->SetHorizontalAlignment(Alignment::Center);
    _clearLabel->SetText(u"CLR");
    _doneLabel->SetHorizontalAlignment(Alignment::Center);
    _doneLabel->SetText(u"OK");
    _hintLabel->SetHorizontalAlignment(Alignment::Center);
    _hintLabel->SetText(u"X:Del  Y:Clr  L/R:123  B/START:OK");

    AddChildTail(_queryLabel.GetPointer());
    AddChildTail(_modeLabel.GetPointer());
    AddChildTail(_clearLabel.GetPointer());
    AddChildTail(_doneLabel.GetPointer());
    AddChildTail(_hintLabel.GetPointer());

    for (int i = 0; i < KEY_COUNT; ++i)
    {
        auto lbl = Label2DView::CreateShared(KEYS[i].w, 16, 8, fontRepository->GetFont(FontType::Medium10));
        lbl->SetHorizontalAlignment(Alignment::Center);
        lbl->SetText(KEYS[i].label);
        _keyLabels[i] = std::move(lbl);
        AddChildTail(_keyLabels[i].GetPointer());
    }

    UpdateQueryText();
}

void SearchKeyboardDialogView::InitVram(const VramContext& vramContext)
{
    BottomSheetView::InitVram(vramContext);
    const auto objVramManager = vramContext.GetObjVramManager();
    if (objVramManager)
    {
        alignas(32) u32 capBuf[RoundedPillTiles::TILE32x16_BYTES / 4];
        alignas(32) u32 midBuf[RoundedPillTiles::TILE32x16_BYTES / 4];
        alignas(32) u32 key21Buf[RoundedPillTiles::TILE32x16_BYTES / 4];
        RoundedPillTiles::BuildSmallPill16(capBuf, midBuf, key21Buf);

        _keyCap21VramOffset = objVramManager->Alloc(RoundedPillTiles::TILE32x16_BYTES);
        dma_ntrCopy32(3, key21Buf, objVramManager->GetVramAddress(_keyCap21VramOffset), RoundedPillTiles::TILE32x16_BYTES);

        _keyCap32VramOffset = objVramManager->Alloc(RoundedPillTiles::TILE32x16_BYTES);
        dma_ntrCopy32(3, capBuf, objVramManager->GetVramAddress(_keyCap32VramOffset), RoundedPillTiles::TILE32x16_BYTES);
    }
}

Rectangle SearchKeyboardDialogView::GetKeyRect(int keyIdx) const
{
    const auto& k = KEYS[keyIdx];
    return Rectangle(_position.x + k.x, _position.y + ROW_Y[k.row] - 3, k.w, 22);
}

Rectangle SearchKeyboardDialogView::GetModeRect() const
{
    return Rectangle(_position.x + 138, _position.y + 14, 32, 22);
}

Rectangle SearchKeyboardDialogView::GetClearRect() const
{
    return Rectangle(_position.x + 172, _position.y + 14, 38, 22);
}

Rectangle SearchKeyboardDialogView::GetDoneRect() const
{
    return Rectangle(_position.x + 212, _position.y + 14, 34, 22);
}

int SearchKeyboardDialogView::HitTest(const Point& p) const
{
    if (GetModeRect().Contains(p))
        return HIT_MODE;
    if (GetClearRect().Contains(p))
        return HIT_CLEAR;
    if (GetDoneRect().Contains(p))
        return HIT_DONE;
    for (int i = 0; i < KEY_COUNT; ++i)
    {
        if (GetKeyRect(i).Contains(p))
            return i;
    }
    return -1;
}

void SearchKeyboardDialogView::ToggleNumericMode()
{
    _numericMode = !_numericMode;
    _modeLabel->SetText(_numericMode ? "ABC" : "123");
    for (int i = 0; i < 10; ++i)
    {
        _keyLabels[i]->SetText(_numericMode ? NUM_ROW_LABELS[i] : KEYS[i].label);
    }
    gUiSoundService.Play(UiSound::ScrollTick);
}

void SearchKeyboardDialogView::UpdateQueryText()
{
    char buf[48];
    u32 matches = 0;
    if (_controller && _controller->GetRomBrowserViewModel().IsValid())
        matches = _controller->GetRomBrowserViewModel()->GetFileInfoManager().GetItemCount();

    if (_query[0] == 0)
        mini_snprintf(buf, sizeof(buf), "Search (%u)", matches);
    else
        mini_snprintf(buf, sizeof(buf), "%s_ (%u)", _query, matches);

    _queryLabel->SetText(buf);
    _lastQueryVersion = _queryVersion;
}

void SearchKeyboardDialogView::ActivateKey(int hitIdx)
{
    if (hitIdx == HIT_MODE)
    {
        ToggleNumericMode();
        return;
    }
    u32 len = strlen(_query);
    if (hitIdx == HIT_CLEAR)
    {
        if (len > 0)
        {
            _query[0] = 0;
            _queryVersion++;
            _controller->SetSearchQuery(_query);
            gUiSoundService.Play(UiSound::Cancel);
        }
        return;
    }
    if (hitIdx == HIT_DONE)
    {
        gUiSoundService.Play(UiSound::Confirm);
        Close();
        return;
    }
    if (hitIdx < 0 || hitIdx >= KEY_COUNT)
        return;

    char ch = (_numericMode && hitIdx < 10) ? NUM_ROW_CHARS[hitIdx] : KEYS[hitIdx].ch;
    if (ch == '\b')
    {
        if (len > 0)
        {
            _query[len - 1] = 0;
            _queryVersion++;
            _controller->SetSearchQuery(_query);
            gUiSoundService.Play(UiSound::Cancel);
        }
        return;
    }

    if (len + 1 < 28)
    {
        _query[len] = ch;
        _query[len + 1] = 0;
        _queryVersion++;
        _controller->SetSearchQuery(_query);
        gUiSoundService.Play(UiSound::ScrollTick);
    }
}

void SearchKeyboardDialogView::Update()
{
    BottomSheetView::Update();
    _queryLabel->SetPosition(_position.x + 12, _position.y + 17);
    _modeLabel->SetPosition(_position.x + 138, _position.y + 17);
    _clearLabel->SetPosition(_position.x + 172, _position.y + 17);
    _doneLabel->SetPosition(_position.x + 212, _position.y + 17);
    _hintLabel->SetPosition(_position.x + 10, _position.y + 138);
    for (int i = 0; i < KEY_COUNT; ++i)
    {
        const auto& k = KEYS[i];
        _keyLabels[i]->SetPosition(_position.x + k.x, _position.y + ROW_Y[k.row]);
    }
    if (_queryVersion != _lastQueryVersion)
    {
        UpdateQueryText();
    }
    ViewContainer::Update();
}

void SearchKeyboardDialogView::Draw(GraphicsContext& graphicsContext)
{
    graphicsContext.SetClipArea(GetBounds());
    u32 oldPrio = graphicsContext.SetPriority(1);

    auto sheetBg = _materialColorScheme->GetColor(md::sys::color::surfaceContainerLow);
    auto restKeyBg = RgbMixer::Lerp(sheetBg, _materialColorScheme->onSurface, 7, 100);
    auto hiBg = RgbMixer::Lerp(sheetBg, _materialColorScheme->primary, 28, 100);

    _queryLabel->SetBackgroundColor(sheetBg);
    _queryLabel->SetForegroundColor(_materialColorScheme->onSurface);

    bool modeActive = (_pressedKey == HIT_MODE || _focusedKey == HIT_MODE);
    _modeLabel->SetBackgroundColor(modeActive ? hiBg : restKeyBg);
    _modeLabel->SetForegroundColor(modeActive ? _materialColorScheme->primary : _materialColorScheme->onSurfaceVariant);

    bool clearActive = (_pressedKey == HIT_CLEAR || _focusedKey == HIT_CLEAR);
    _clearLabel->SetBackgroundColor(clearActive ? hiBg : restKeyBg);
    _clearLabel->SetForegroundColor(clearActive ? _materialColorScheme->onSurface : _materialColorScheme->onSurfaceVariant);

    bool doneActive = (_pressedKey == HIT_DONE || _focusedKey == HIT_DONE);
    _doneLabel->SetBackgroundColor(doneActive ? _materialColorScheme->primary : hiBg);
    _doneLabel->SetForegroundColor(doneActive ? _materialColorScheme->onPrimary : _materialColorScheme->primary);

    _hintLabel->SetBackgroundColor(sheetBg);
    _hintLabel->SetForegroundColor(_materialColorScheme->onSurfaceVariant);

    for (int i = 0; i < KEY_COUNT; ++i)
    {
        bool active = (i == _pressedKey || i == _focusedKey);
        auto kBg = active ? hiBg : restKeyBg;
        _keyLabels[i]->SetBackgroundColor(kBg);
        _keyLabels[i]->SetForegroundColor(active ? _materialColorScheme->primary : _materialColorScheme->onSurface);

        if (_keyCap21VramOffset != 0 || _keyCap32VramOffset != 0)
        {
            const auto& k = KEYS[i];
            int ky = _position.y + ROW_Y[k.row];
            u32 capPalRow = graphicsContext.GetPaletteManager().AllocRow(
                GradientPalette(kBg, kBg), ky, ky + 16);
            u32 tileOff = (k.w <= 24) ? _keyCap21VramOffset : _keyCap32VramOffset;
            auto oam = graphicsContext.GetOamManager().AllocOams(1);
            OamBuilder::OamWithSize<32, 16>(_position.x + k.x, ky, tileOff >> 7)
                .WithPalette16(capPalRow)
                .WithPriority(graphicsContext.GetPriority())
                .Build(oam[0]);
        }
    }

    BottomSheetView::Draw(graphicsContext);
    graphicsContext.SetPriority(oldPrio);
    graphicsContext.ResetClipArea();
}

void SearchKeyboardDialogView::VBlank()
{
    BottomSheetView::VBlank();
}

bool SearchKeyboardDialogView::HandleInput(const InputProvider& inputProvider, FocusManager& focusManager)
{
    (void)focusManager;
    if (inputProvider.Triggered(InputKey::B) || inputProvider.Triggered(InputKey::Start))
    {
        gUiSoundService.Play(UiSound::Confirm);
        Close();
        return true;
    }
    if (inputProvider.Triggered(InputKey::Y))
    {
        ActivateKey(HIT_CLEAR);
        return true;
    }
    if (inputProvider.Triggered(InputKey::X))
    {
        ActivateKey(KEY_COUNT - 1); // DEL
        return true;
    }
    if (inputProvider.Triggered(InputKey::L) || inputProvider.Triggered(InputKey::R))
    {
        ToggleNumericMode();
        return true;
    }
    if (inputProvider.Triggered(InputKey::A))
    {
        ActivateKey(_focusedKey);
        return true;
    }
    return false;
}

SharedPtr<View> SearchKeyboardDialogView::MoveFocus(
    const SharedPtr<View>& currentFocus, FocusMoveDirection direction, View* source)
{
    (void)currentFocus;
    (void)source;
    auto focusViewForKey = [this](int k) -> SharedPtr<View>
    {
        if (k == HIT_MODE) return _modeLabel;
        if (k == HIT_CLEAR) return _clearLabel;
        if (k == HIT_DONE) return _doneLabel;
        return _keyLabels[k];
    };

    if (_focusedKey >= HIT_CLEAR)
    {
        if (direction == FocusMoveDirection::Left)
            _focusedKey = (_focusedKey == HIT_MODE) ? HIT_DONE : ((_focusedKey == HIT_CLEAR) ? HIT_MODE : HIT_CLEAR);
        else if (direction == FocusMoveDirection::Right)
            _focusedKey = (_focusedKey == HIT_MODE) ? HIT_CLEAR : ((_focusedKey == HIT_CLEAR) ? HIT_DONE : HIT_MODE);
        else if (direction == FocusMoveDirection::Down)
            _focusedKey = (_focusedKey == HIT_MODE) ? 5 : ((_focusedKey == HIT_CLEAR) ? 7 : 9);
        else if (direction == FocusMoveDirection::Up)
            _focusedKey = (_focusedKey == HIT_MODE) ? 25 : ((_focusedKey == HIT_CLEAR) ? 26 : 27);
        gUiSoundService.Play(UiSound::ScrollTick);
        return focusViewForKey(_focusedKey);
    }

    if (direction == FocusMoveDirection::Left)
    {
        _focusedKey = (_focusedKey + KEY_COUNT - 1) % KEY_COUNT;
    }
    else if (direction == FocusMoveDirection::Right)
    {
        _focusedKey = (_focusedKey + 1) % KEY_COUNT;
    }
    else if (direction == FocusMoveDirection::Up || direction == FocusMoveDirection::Down)
    {
        int curRow = KEYS[_focusedKey].row;
        if (direction == FocusMoveDirection::Up && curRow == 0)
        {
            _focusedKey = (_focusedKey <= 6) ? HIT_MODE : ((_focusedKey <= 8) ? HIT_CLEAR : HIT_DONE);
            gUiSoundService.Play(UiSound::ScrollTick);
            return focusViewForKey(_focusedKey);
        }
        int dir = (direction == FocusMoveDirection::Up) ? -1 : 1;
        int targetRow = (curRow + dir + 3) % 3;
        int targetX = KEYS[_focusedKey].x;
        int bestIdx = _focusedKey;
        int bestDist = 9999;
        for (int i = 0; i < KEY_COUNT; ++i)
        {
            if (KEYS[i].row != targetRow)
                continue;
            int d = std::abs(static_cast<int>(KEYS[i].x) - targetX);
            if (d < bestDist)
            {
                bestDist = d;
                bestIdx = i;
            }
        }
        _focusedKey = bestIdx;
    }
    gUiSoundService.Play(UiSound::ScrollTick);
    return _keyLabels[_focusedKey];
}

void SearchKeyboardDialogView::HandlePenDown(const Point& touchPoint, FocusManager& focusManager)
{
    BottomSheetView::HandlePenDown(touchPoint, focusManager);
    _pressedKey = HitTest(touchPoint);
    if (_pressedKey >= 0 && _pressedKey < KEY_COUNT)
    {
        _focusedKey = _pressedKey;
        focusManager.Focus(_keyLabels[_focusedKey]);
    }
}

void SearchKeyboardDialogView::HandlePenMove(const Point& touchPoint, FocusManager& focusManager)
{
    BottomSheetView::HandlePenMove(touchPoint, focusManager);
    if (_pressedKey >= 0)
    {
        int cur = HitTest(touchPoint);
        if (cur != _pressedKey)
            _pressedKey = -1;
    }
}

void SearchKeyboardDialogView::HandlePenUp(const Point& lastTouchPoint, FocusManager& focusManager)
{
    int hit = HitTest(lastTouchPoint);
    if (_pressedKey >= 0 && hit == _pressedKey)
    {
        ActivateKey(hit);
    }
    _pressedKey = -1;
    BottomSheetView::HandlePenUp(lastTouchPoint, focusManager);
}

void SearchKeyboardDialogView::Close()
{
    _controller->HideSearch();
}
