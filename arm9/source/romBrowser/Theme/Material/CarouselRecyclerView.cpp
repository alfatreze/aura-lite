#include "common.h"
#include <string.h>
#include <algorithm>
#include <libtwl/mem/memVram.h>
#include "gui/Gx.h"
#include "gui/GraphicsContext.h"
#include "gui/materialDesign.h"
#include "gui/VramContext.h"
#include "themes/material/MaterialColorScheme.h"
#include "romBrowser/FileType/FileCover.h"
#include "core/math/SinTable.h"
#include "core/math/RgbMixer.h"
#include "carouselMask.h"
#include "animation/Interpolator.h"
#include "gui/input/InputProvider.h"
#include "bgm/UiSoundService.h"
#include "MaterialCoverView.h"
#include "CarouselRecyclerView.h"

namespace
{
    // Centered 5-box DS retail case CoverFlow sitting cleanly inside y=34..164
    constexpr int CENTER_X      = 128;
    constexpr int CENTER_Y      = 98;
    constexpr int W_CENTER      = 88;  // ~10:9 square DS case
    constexpr int H_CENTER      = 80;
    constexpr int W_NEAR        = 70;
    constexpr int H_NEAR        = 64;
    constexpr int DX_NEAR       = 56;
    constexpr int W_FAR         = 54;
    constexpr int H_FAR         = 50;
    constexpr int DX_FAR        = 98;
    constexpr int DX_BEYOND     = 44;

    void drawCoverBorder(int x, int y, int w, int h, const Rgb<5, 5, 5>& borderCol, const Rgb<5, 5, 5>& innerCol, bool focused)
    {
        Gx::TexImageParam(0, false, false, false, false, GX_TEXSIZE_8,
            GX_TEXSIZE_8, GX_TEXFMT_NONE, false, GX_TEXGEN_NONE);

        auto emitQ = [](int x0, int y0, int x1, int y1, s16 z, const Rgb<5, 5, 5>& col, u8 alpha, u32 polyId)
        {
            Gx::PolygonAttr(GX_LIGHTMASK_NONE, GX_POLYGON_MODE_MODULATE, GX_DISPLAY_MODE_FRONT,
                false, false, false, GX_DEPTH_FUNC_LESS, false, alpha, polyId);
            Gx::Begin(GX_PRIMITIVE_QUAD);
            Gx::Color(col);
            gx_vtx16(static_cast<s16>(x0 << 6), static_cast<s16>(y0 << 3), static_cast<s16>(z << 6));
            gx_vtx16(static_cast<s16>(x0 << 6), static_cast<s16>(y1 << 3), static_cast<s16>(z << 6));
            gx_vtx16(static_cast<s16>(x1 << 6), static_cast<s16>(y1 << 3), static_cast<s16>(z << 6));
            gx_vtx16(static_cast<s16>(x1 << 6), static_cast<s16>(y0 << 3), static_cast<s16>(z << 6));
            Gx::End();
        };

        // Backdrop card rectangle (ensures clean Z depth before cover quad renders)
        emitQ(x, y, x + w, y + h, 0, innerCol, 31, 0);

        if (focused)
        {
            // Tight luminous accent ring around center DS box
            emitQ(x - 2, y - 2, x + w + 2, y, 0, borderCol, 30, 62);
            emitQ(x - 2, y + h, x + w + 2, y + h + 2, 0, borderCol, 30, 62);
            emitQ(x - 2, y, x, y + h, 0, borderCol, 30, 62);
            emitQ(x + w, y, x + w + 2, y + h, 0, borderCol, 30, 62);
        }
        else
        {
            // Subtle 1px frame around flanking boxes
            emitQ(x - 1, y - 1, x + w + 1, y, 0, borderCol, 16, 61);
            emitQ(x - 1, y + h, x + w + 1, y + h + 1, 0, borderCol, 16, 61);
            emitQ(x - 1, y, x, y + h, 0, borderCol, 16, 61);
            emitQ(x + w, y, x + w + 1, y + h, 0, borderCol, 16, 61);
        }
        Gx::Color(31, 31, 31);
    }
}

u32 CarouselRecyclerView::sMaskTextureVramOffset;

void CarouselRecyclerView::UploadGraphics(const VramContext& vramContext)
{
    const auto textureVramManager = vramContext.GetTexVramManager();
    if (textureVramManager)
    {
        sMaskTextureVramOffset = textureVramManager->Alloc(carouselMaskBitmapLen);
        dma_ntrCopy32(3, carouselMaskBitmap, textureVramManager->GetVramAddress(sMaskTextureVramOffset), carouselMaskBitmapLen);
    }
}

void CarouselRecyclerView::Update()
{
    if (_itemCount == 0)
    {
        return;
    }

    _scrollAnimator.Update();

    int rangeStartIndex = _scrollAnimator.GetValue().Int() - 3;
    int rangeEndIndex = _scrollAnimator.GetValue().Int() + 1 + 3;
    rangeStartIndex = std::clamp(rangeStartIndex, 0, (int)_itemCount - 1);
    rangeEndIndex = std::clamp(rangeEndIndex, 0, (int)_itemCount);

    if (_curRangeStart != rangeStartIndex || _curRangeLength != rangeEndIndex - rangeStartIndex)
    {
        LOG_DEBUG("range: %d - %d\n", rangeStartIndex, rangeEndIndex - 1);
        if (_curRangeLength != 0)
        {
            if (_curRangeStart < rangeStartIndex)
                ReleaseRange(_curRangeStart, rangeStartIndex);

            if (rangeEndIndex < _curRangeStart + _curRangeLength)
                ReleaseRange(rangeEndIndex, _curRangeStart + _curRangeLength);
        }

        BindRange(rangeStartIndex, rangeEndIndex);

        _curRangeStart = rangeStartIndex;
        _curRangeLength = rangeEndIndex - rangeStartIndex;
    }

    for (u32 i = _viewPoolFreeCount; i < _viewPool.size(); i++)
    {
        UpdateItemPosition(i);
        _viewPool[i].view->Update();
    }
}

void CarouselRecyclerView::Draw(GraphicsContext& graphicsContext)
{
    const Rgb<5, 5, 5> focusRingCol(_materialColorScheme->primary);
    const Rgb<5, 5, 5> dimRingCol(RgbMixer::Lerp(_materialColorScheme->inverseOnSurface, _materialColorScheme->onSurface, 26, 100));
    const Rgb<5, 5, 5> cardBacking(_materialColorScheme->surfaceBright);
    fix32<12> scrollVal = _scrollAnimator.GetValue();

    for (u32 i = _viewPoolFreeCount; i < _viewPool.size(); i++)
    {
        int x = (_viewPoolEx[i].xPosition + 0.5).Int();
        int y = (_viewPoolEx[i].yPosition + 0.5).Int();
        int w = (_viewPoolEx[i].width + 0.5).Int();
        int h = (_viewPoolEx[i].height + 0.5).Int();

        if (x + w <= 0 || x >= 256 || w <= 4 || h <= 4)
            continue;

        fix32<12> dist = (_viewPool[i].itemIdx - scrollVal).Abs();
        bool isCenter = (dist < fix32<12>(0.35));
        s16 zDepth = static_cast<s16>(-4 - (dist * 8).Int());

        graphicsContext.SetPolygonId(i);
        Gx::MtxIdentity();
        Gx::MtxTranslate(0, 0, fix32<12>(zDepth) / 64);

        drawCoverBorder(x, y, w, h, isCenter ? focusRingCol : dimRingCol, cardBacking, isCenter);

        Gx::MtxIdentity();
        Gx::MtxTranslate(0, 0, fix32<12>(zDepth) / 64);
        auto* coverView = static_cast<MaterialCoverView*>(_viewPool[i].view.GetPointer());
        coverView->SetPosition(x, y);
        coverView->SetRenderBox(w, h, _viewPoolEx[i].tint);
        coverView->Draw(graphicsContext);
    }

    Gx::MtxIdentity();
}

bool CarouselRecyclerView::HandleInput(const InputProvider& inputProvider, FocusManager& focusManager)
{
    if (_shoulderPagingEnabled && _itemCount != 0 && inputProvider.Triggered(InputKey::L | InputKey::R))
    {
        int direction = inputProvider.Triggered(InputKey::L) ? -1 : 1;
        int selected = std::clamp(_selectedItem->itemIdx + 10 * direction, 0, (int)_itemCount - 1);

        focusManager.Unfocus();
        SetSelectedItem(selected, false);
        focusManager.Focus(_selectedItem->view);
        return true;
    }

    return View::HandleInput(inputProvider, focusManager);
}

void CarouselRecyclerView::HandlePenDown(const Point& touchPoint, FocusManager& focusManager)
{
    if (GetBounds().Contains(touchPoint))
    {
        _penDown = true;
        _penDownPosition = touchPoint;
        _lastTouchX = touchPoint.x;
        _hasScrollStarted = false;
        _penDownScrollOffset = _scrollAnimator.GetValue();
        _flickTracker.Reset();

        for (u32 i = _viewPoolFreeCount; i < _viewPool.size(); i++)
        {
            Rectangle bounds(
                _viewPoolEx[i].xPosition.Int(),
                _viewPoolEx[i].yPosition.Int(),
                _viewPoolEx[i].width.Int(),
                _viewPoolEx[i].height.Int());
            if (bounds.Contains(touchPoint))
            {
                _viewPool[i].view->HandlePenDown(touchPoint, focusManager);
            }
        }
    }
}

void CarouselRecyclerView::HandlePenMove(const Point& touchPoint, FocusManager& focusManager)
{
    if (!_penDown)
    {
        return;
    }

    if (!_hasScrollStarted)
    {
        for (u32 i = _viewPoolFreeCount; i < _viewPool.size(); i++)
        {
            _viewPool[i].view->HandlePenMove(touchPoint, focusManager);
            if (focusManager.GetCurrentFocus().GetPointer() == _viewPool[i].view.GetPointer())
            {
                SetSelectedItem(_viewPool[i].itemIdx, false);
            }
        }

        int dx = touchPoint.x - _penDownPosition.x;
        int dy = touchPoint.y - _penDownPosition.y;
        if (dx * dx + dy * dy > 7 * 7)
        {
            bool shouldScrollStart = std::abs(touchPoint.x - _penDownPosition.x) > std::abs(touchPoint.y - _penDownPosition.y);
            if (shouldScrollStart)
            {
                _hasScrollStarted = true;
            }
            else
            {
                _penDown = false; //wrong direction drag, so cancel it
            }

            for (u32 i = _viewPoolFreeCount; i < _viewPool.size(); i++)
            {
                _viewPool[i].view->HandlePenUp(Point(-1, -1), focusManager);
            }
        }
    }
    else
    {
        int dx = touchPoint.x - _lastTouchX;
        _lastTouchX = touchPoint.x;
        _flickTracker.PushDelta(dx);

        fix32<12> newScrollOffset = _penDownScrollOffset + fix32<12>(_penDownPosition.x - touchPoint.x) * (2.5 / COVER_WIDTH);
        if (newScrollOffset < 0)
        {
            newScrollOffset = 0;
            _penDownScrollOffset = 0;
            _penDownPosition.x = touchPoint.x;
        }
        else if (newScrollOffset > (int)_itemCount - 1)
        {
            newScrollOffset = (int)_itemCount - 1;
            _penDownScrollOffset = newScrollOffset;
            _penDownPosition.x = touchPoint.x;
        }

        _scrollAnimator = Animator<fix32<12>>(newScrollOffset);
    }
}

void CarouselRecyclerView::HandlePenUp(const Point& lastTouchPoint, FocusManager& focusManager)
{
    if (!_penDown)
    {
        return;
    }

    if (_hasScrollStarted && _itemCount > 0)
    {
        fix32<12> avgVx = _flickTracker.ComputeAverageVelocity();
        fix32<12> flickItems = _reducedMotion
            ? fix32<12>(0)
            : (-avgVx * (2.5 / COVER_WIDTH) * 8).Clamp(fix32<12>(-6), fix32<12>(6));
        int targetIdx = std::clamp((_scrollAnimator.GetValue() + flickItems + 0.5).Int(), 0, (int)_itemCount - 1);
        SetSelectedItem(targetIdx, false);
        if (_selectedItem)
            focusManager.Focus(_selectedItem->view);
    }

    for (u32 i = _viewPoolFreeCount; i < _viewPool.size(); i++)
    {
        _viewPool[i].view->HandlePenUp(lastTouchPoint, focusManager);
        if (focusManager.GetCurrentFocus().GetPointer() == _viewPool[i].view.GetPointer())
        {
            SetSelectedItem(_viewPool[i].itemIdx, false);
        }
    }

    _penDown = false;
    _hasScrollStarted = false;
}

void CarouselRecyclerView::SetSelectedItem(int itemIdx, bool initial)
{
    int prevIdx = _selectedItem ? _selectedItem->itemIdx : -1;
    CoverFlowRecyclerViewBase::SetSelectedItem(itemIdx, initial);

    if (itemIdx < 0 || itemIdx >= (int)_itemCount)
    {
        return;
    }

    if (!initial && prevIdx != itemIdx)
    {
        gUiSoundService.Play(UiSound::ScrollTick);
    }

    if (initial || _reducedMotion)
    {
        _scrollAnimator = Animator<fix32<12>>(itemIdx);
    }
    else
    {
        _scrollAnimator.Goto(itemIdx, md::sys::motion::duration::medium4, &md::sys::motion::easing::standard);
    }
}

void CarouselRecyclerView::UpdateItemPosition(int viewPoolIndex)
{
    auto& item = _viewPool[viewPoolIndex];
    auto& itemEx = _viewPoolEx[viewPoolIndex];
    fix32<12> rel = fix32<12>(item.itemIdx) - _scrollAnimator.GetValue();
    fix32<12> absRel = rel.Abs();
    fix32<12> sign = (rel < 0) ? fix32<12>(-1) : fix32<12>(1);

    fix32<12> cxOffset;
    fix32<12> width;
    fix32<12> height;
    int tint = 31;

    if (absRel <= 1)
    {
        fix32<12> t = absRel;
        cxOffset = sign * Interpolator::InterpolateLinear<fix32<12>>(0, DX_NEAR, t);
        width = Interpolator::InterpolateLinear<fix32<12>>(W_CENTER, W_NEAR, t);
        height = Interpolator::InterpolateLinear<fix32<12>>(H_CENTER, H_NEAR, t);
        tint = 31 - ((t * 6).Int());
    }
    else if (absRel <= 2)
    {
        fix32<12> t = absRel - 1;
        cxOffset = sign * Interpolator::InterpolateLinear<fix32<12>>(DX_NEAR, DX_FAR, t);
        width = Interpolator::InterpolateLinear<fix32<12>>(W_NEAR, W_FAR, t);
        height = Interpolator::InterpolateLinear<fix32<12>>(H_NEAR, H_FAR, t);
        tint = 25 - ((t * 6).Int());
    }
    else
    {
        fix32<12> beyond = absRel - 2;
        cxOffset = sign * (fix32<12>(DX_FAR) + beyond * DX_BEYOND);
        width = W_FAR;
        height = H_FAR;
        tint = 18;
    }

    fix32<12> cx = fix32<12>(CENTER_X) + cxOffset;
    itemEx.xPosition = cx - (width / 2);
    itemEx.yPosition = fix32<12>(CENTER_Y) - (height / 2);
    itemEx.width = width;
    itemEx.height = height;
    itemEx.tint = static_cast<u8>(std::clamp(tint, 16, 31));
}
