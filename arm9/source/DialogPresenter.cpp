#include "common.h"
#include <algorithm>
#include <libtwl/dma/dmaNitro.h>
#include <nds/arm9/background.h>
#include "gui/StackVramManager.h"
#include "gui/VramContext.h"
#include "bottomSheetBg.h"
#include "scrim.h"
#include "gui/materialDesign.h"
#include "gui/GraphicsContext.h"
#include "DialogPresenter.h"

namespace
{
    constexpr int DRAWER_OPEN_X = 88;
    constexpr int DRAWER_CLOSED_X = 256;
    constexpr int DRAWER_EDGE_TILE_IDX = 8;
    constexpr int DRAWER_SOLID_TILE_IDX = 9;
    constexpr int DRAWER_MAP_BASE = 12;
}

DialogPresenter::DialogPresenter(FocusManager* focusManager, StackVramManager* vramManager)
    : _focusManager(focusManager), _vramManager(vramManager)
    , _scrimAnimator(0), _yAnimator(192), _xAnimator(DRAWER_CLOSED_X)
{
    _baseVramState = _vramManager->GetState();
}

void DialogPresenter::ShowDialog(SharedPtr<DialogView> dialog)
{
    if (!_nextDialog)
    {
        _nextDialog = std::move(dialog);
    }
    if (_curState == State::BottomSheetVisible)
    {
        _newState = State::BottomSheetClosing;
    }
}

void DialogPresenter::CloseDialog()
{
    if (!_currentDialog || _curState != State::BottomSheetVisible)
        return;

    _drawerDragActive = false;
    _drawerDragTriggered = false;
    _newState = State::BottomSheetClosing;
}

void DialogPresenter::Update()
{
    if (_curState != _newState)
    {
        _curState = _newState;
        switch (_curState)
        {
            case State::BottomSheetVisible:
            {
                if (_reducedMotion)
                {
                    _scrimAnimator = Animator<int>(5, 5, 1, &md::sys::motion::easing::linear);
                    if (IsCurrentSideDrawer())
                        _xAnimator = Animator<int>(DRAWER_OPEN_X);
                    else
                        _yAnimator = Animator<int>(32);
                }
                else
                {
                    _scrimAnimator.Goto(5, md::sys::motion::duration::short2,
                        &md::sys::motion::easing::linear);
                    if (IsCurrentSideDrawer())
                    {
                        _xAnimator = Animator<int>(DRAWER_CLOSED_X);
                        _xAnimator.Goto(DRAWER_OPEN_X, md::sys::motion::duration::medium2,
                            &md::sys::motion::easing::emphasizedDecelerate);
                    }
                    else
                    {
                        _yAnimator = Animator<int>(192);
                        _yAnimator.Goto(32, md::sys::motion::duration::long2,
                            &md::sys::motion::easing::emphasizedDecelerate);
                    }
                }
                if (!_oldFocus)
                {
                    _oldFocus = _focusManager->GetCurrentFocus();
                }
                _currentDialog->Focus(*_focusManager);
                break;
            }
            case State::BottomSheetClosing:
            {
                if (!_nextDialog)
                {
                    if (_reducedMotion)
                    {
                        _scrimAnimator = Animator<int>(0, 0, 1, &md::sys::motion::easing::linear);
                    }
                    else
                    {
                        _scrimAnimator.Goto(0, md::sys::motion::duration::short4,
                            &md::sys::motion::easing::emphasizedAccelerate);
                    }
                    if (_oldFocus)
                    {
                        _focusManager->Focus(_oldFocus);
                        _oldFocus = nullptr;
                    }
                }
                if (IsCurrentSideDrawer())
                {
                    if (_reducedMotion)
                    {
                        _xAnimator = Animator<int>(DRAWER_CLOSED_X);
                    }
                    else
                    {
                        _xAnimator.Goto(DRAWER_CLOSED_X, md::sys::motion::duration::short4,
                            &md::sys::motion::easing::emphasizedAccelerate);
                    }
                }
                else
                {
                    if (_reducedMotion)
                    {
                        _yAnimator = Animator<int>(192);
                    }
                    else
                    {
                        _yAnimator.Goto(192, md::sys::motion::duration::short4,
                            &md::sys::motion::easing::emphasizedAccelerate);
                    }
                }
                break;
            }
            default:
            {
                break;
            }
        }
    }
    switch (_curState)
    {
        case State::Idle:
        {
            if (!_currentDialog && _nextDialog)
            {
                _currentDialog = std::move(_nextDialog);
                _initVram = true;
                _newState = State::BottomSheetVisible;
            }
            break;
        }
        case State::BottomSheetVisible:
        {
            if (IsCurrentSideDrawer())
            {
                if (!_drawerDragTriggered && !_xAnimator.IsFinished())
                    _xAnimator.Update();
            }
            else
            {
                if (!_yAnimator.IsFinished())
                    _yAnimator.Update();
            }
            break;
        }
        case State::BottomSheetClosing:
        {
            auto& activeAnim = IsCurrentSideDrawer() ? _xAnimator : _yAnimator;
            if (!activeAnim.IsFinished())
            {
                activeAnim.Update();
            }
            else
            {
                _newState = State::Idle;
                _currentDialog.Reset();
            }
            break;
        }
    }
    if (_currentDialog)
    {
        if (IsCurrentSideDrawer())
        {
            _currentDialog->SetPosition(_xAnimator.GetValue(), 0);
        }
        else
        {
            _currentDialog->SetPosition(_currentDialog->GetPosition().x, _yAnimator.GetValue());
        }
        _currentDialog->Update();
    }
}

void DialogPresenter::ApplyClipArea(GraphicsContext& graphicsContext) const
{
    if (_currentDialog)
    {
        graphicsContext.SetClipArea(_currentDialog->GetFullyCoveredArea(), true);
    }
}

void DialogPresenter::VBlank()
{
    if (IsCurrentSideDrawer())
    {
        REG_BG1CNT = BG_64x32 | BG_PRIORITY_1 | BG_COLOR_16 | BG_MAP_BASE(DRAWER_MAP_BASE) | BG_TILE_BASE(0);
        REG_BG1HOFS = DRAWER_CLOSED_X - _xAnimator.GetValue();
        REG_BG1VOFS = 0;
    }
    else
    {
        REG_BG1CNT = BG_32x64 | BG_PRIORITY_1 | BG_COLOR_16 | BG_MAP_BASE(8) | BG_TILE_BASE(0);
        REG_BG1HOFS = 0;
        REG_BG1VOFS = -_yAnimator.GetValue();
    }

    if (_initVram && _currentDialog)
    {
        _vramManager->SetState(_baseVramState);
        _currentDialog->InitVram(VramContext(nullptr, _vramManager, nullptr, nullptr));
        _initVram = false;
    }

    if (_currentDialog)
        _currentDialog->VBlank();

    if (!_scrimAnimator.IsFinished())
    {
        _scrimAnimator.Update();
        int scrimBlend = _scrimAnimator.GetValue();
        REG_BLDALPHA = ((16 - scrimBlend) << 8) | scrimBlend;
    }
}

void DialogPresenter::InitVram()
{
    dma_ntrCopy32(3, scrimTiles, (vu8*)BG_GFX, scrimTilesLen);
    dma_ntrCopy32(3, bottomSheetBgTiles, (vu8*)BG_GFX + 64, bottomSheetBgTilesLen);

    // Tile 8: 1px left border (color 12) + 7px solid surface (color 15)
    // Tile 9: solid surface (color 15)
    vu32* extraTiles = (vu32*)((u8*)BG_GFX + scrimTilesLen + bottomSheetBgTilesLen);
    for (int row = 0; row < 8; row++)
    {
        extraTiles[row] = 0xFFFFFFFCu;
        extraTiles[8 + row] = 0xFFFFFFFFu;
    }

    dma_ntrCopy32(3, bottomSheetBgMap, (vu8*)BG_GFX + 0x4000, bottomSheetBgMapLen);
    dma_ntrCopy32(3, scrimMap, (vu8*)BG_GFX + 0x5000, scrimMapLen);

    // Build BG_64x32 SideDrawer map at map base 12 (0x6000..0x6FFF):
    // Left screenblock (cols 0..31) = transparent tile 0
    // Right screenblock (cols 32..63) = drawer panel starting at col 0 (168 px = 21 tiles)
    vu16* drawerMapLeft = (vu16*)((u8*)BG_GFX + 0x6000);
    vu16* drawerMapRight = (vu16*)((u8*)BG_GFX + 0x6800);
    for (int y = 0; y < 32; y++)
    {
        for (int x = 0; x < 32; x++)
        {
            drawerMapLeft[y * 32 + x] = 0;
            if (x == 0)
                drawerMapRight[y * 32 + x] = DRAWER_EDGE_TILE_IDX;
            else if (x <= 20)
                drawerMapRight[y * 32 + x] = DRAWER_SOLID_TILE_IDX;
            else
                drawerMapRight[y * 32 + x] = 0;
        }
    }

    REG_BG1CNT = BG_32x64 | BG_PRIORITY_1 | BG_COLOR_16 | BG_MAP_BASE(8) | BG_TILE_BASE(0);
    REG_BG1HOFS = 0;
    REG_BG1VOFS = 0;

    REG_BG2CNT = BG_32x32 | BG_PRIORITY_2 | BG_COLOR_16 | BG_MAP_BASE(10) | BG_TILE_BASE(0);
    REG_BG2HOFS = 0;
    REG_BG2VOFS = 0;

    REG_BLDCNT = 0x3944;
    REG_BLDALPHA = (16 << 8) | 0;
}

void DialogPresenter::HandlePenDown(const Point& touchPoint, FocusManager& focusManager)
{
    if (_curState == State::BottomSheetVisible && _currentDialog)
    {
        if (IsCurrentSideDrawer() && touchPoint.x >= _xAnimator.GetValue())
        {
            _drawerDragActive = true;
            _drawerDragTriggered = false;
            _drawerDragStartX = touchPoint.x;
            _drawerDragStartPos = _xAnimator.GetValue();
        }
        _currentDialog->HandlePenDown(touchPoint, focusManager);
    }
}

void DialogPresenter::HandlePenMove(const Point& touchPoint, FocusManager& focusManager)
{
    if (_curState == State::BottomSheetVisible && _currentDialog)
    {
        if (IsCurrentSideDrawer() && _drawerDragActive)
        {
            int dx = touchPoint.x - _drawerDragStartX;
            if (!_drawerDragTriggered && dx > 10)
            {
                _drawerDragTriggered = true;
                _currentDialog->HandlePenUp(Point(-1, -1), focusManager);
            }
            if (_drawerDragTriggered)
            {
                int nextX = std::clamp(_drawerDragStartPos + dx, DRAWER_OPEN_X, DRAWER_CLOSED_X);
                _xAnimator = Animator<int>(nextX);
                return;
            }
        }
        _currentDialog->HandlePenMove(touchPoint, focusManager);
    }
}

void DialogPresenter::HandlePenUp(const Point& lastTouchPoint, FocusManager& focusManager)
{
    if (_curState == State::BottomSheetVisible && _currentDialog)
    {
        if (IsCurrentSideDrawer() && _drawerDragActive)
        {
            bool wasDragging = _drawerDragTriggered;
            _drawerDragActive = false;
            _drawerDragTriggered = false;
            if (wasDragging)
            {
                if (_xAnimator.GetValue() > DRAWER_OPEN_X + 44)
                {
                    _currentDialog->RequestClose();
                }
                else
                {
                    if (_reducedMotion)
                        _xAnimator = Animator<int>(DRAWER_OPEN_X);
                    else
                        _xAnimator.Goto(DRAWER_OPEN_X, md::sys::motion::duration::short3,
                            &md::sys::motion::easing::emphasizedDecelerate);
                }
                return;
            }
        }
        _currentDialog->HandlePenUp(lastTouchPoint, focusManager);
    }
}
