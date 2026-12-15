#include "common.h"
#include <algorithm>
#include <ctype.h>
#include "core/mini-printf.h"
#include "core/StringUtil.h"
#include "IconGridItemView.h"
#include "gui/GraphicsContext.h"
#include "gui/input/InputProvider.h"
#include "bgm/UiSoundService.h"
#include "RomBrowserView.h"

namespace
{
    char normalizeInitialChar(const char* name)
    {
        if (!name || name[0] == 0)
            return '*';
        unsigned char c = static_cast<unsigned char>(name[0]);
        if (isalpha(c))
            return static_cast<char>(toupper(c));
        if (isdigit(c))
            return '#';
        return '*';
    }
}

RomBrowserView::RomBrowserView(
    SharedPtr<RomBrowserViewModel> viewModel,
    const RomBrowserDisplayMode& displayMode,
    const IThemeFileIconFactory* themeFileIconFactory,
    const IRomBrowserViewFactory* romBrowserViewFactory,
    VBlankTextureLoader* vblankTextureLoader)
    : _viewModel(std::move(viewModel)), _isVertical(displayMode.IsVertical())
{
    _fileGridView = displayMode.CreateRecyclerView(romBrowserViewFactory);
    _fileGridView->SetShoulderPagingEnabled(false);
    _fileGridView->SetSwipeLeftCallback(OnSwipeLeft, this);
    if (_viewModel.IsValid())
    {
        _fileGridView->SetReducedMotion(_viewModel->GetRomBrowserController()->GetAppSettings().reducedMotion);
    }
    if (!displayMode.IsVertical() && _viewModel.IsValid() &&
        _viewModel->GetRomBrowserController()->GetRomBrowserDisplaySettings().layout == RomBrowserLayout::HorizontalIconGrid)
    {
        _fileGridView->SetMaxRows(_viewModel->GetRomBrowserController()->GetAppSettings().gridRows);
    }
    AddChildTail(_fileGridView.GetPointer());
    _fileRecyclerAdapter = displayMode.CreateRecyclerAdapter(
        _viewModel.GetPointer(), themeFileIconFactory, romBrowserViewFactory, vblankTextureLoader);
}

void RomBrowserView::OnSwipeLeft(int itemIndex, void* arg)
{
    auto* self = static_cast<RomBrowserView*>(arg);
    if (!self->_viewModel.IsValid())
        return;

    auto& fileInfoManager = self->_viewModel->GetFileInfoManager();
    if (itemIndex >= 0 && (u32)itemIndex < fileInfoManager.GetItemCount())
    {
        self->_viewModel->SetSelectedItem(itemIndex);
        self->_viewModel->GetRomBrowserController()->ShowGameInfo(fileInfoManager.GetItem(itemIndex));
    }
}

void RomBrowserView::JumpByLetter(int direction, FocusManager& focusManager)
{
    if (!_viewModel.IsValid() || !_fileGridView.IsValid())
        return;

    const auto& fim = _viewModel->GetFileInfoManager();
    int count = static_cast<int>(fim.GetItemCount());
    if (count <= 1)
        return;

    const bool cleanNames = _viewModel->GetRomBrowserController()->GetAppSettings().cleanFilenames;
    auto getBucket = [&](int index) -> char
    {
        const char* raw = fim.GetItem(index).GetFileName();
        if (!cleanNames)
            return normalizeInitialChar(raw);
        char cleanBuf[64];
        StringUtil::CleanRomDisplayName(cleanBuf, raw, sizeof(cleanBuf));
        return normalizeInitialChar(cleanBuf);
    };

    int cur = std::clamp(_viewModel->GetSelectedItem(), 0, count - 1);
    char curBucket = getBucket(cur);
    int target = -1;

    for (int step = 1; step < count; ++step)
    {
        int idx = (cur + direction * step + count * 2) % count;
        char b = getBucket(idx);
        if (b != curBucket)
        {
            target = idx;
            // When stepping backwards, snap to the first entry in that letter group
            if (direction < 0)
            {
                int prevIdx = (target - 1 + count) % count;
                while (prevIdx != target && getBucket(prevIdx) == b)
                {
                    target = prevIdx;
                    if (target == 0)
                        break;
                    prevIdx = (target - 1 + count) % count;
                }
            }
            break;
        }
    }

    if (target < 0)
    {
        target = std::clamp(cur + direction * 8, 0, count - 1);
    }

    _fileGridView->SelectItem(target, focusManager);
    _viewModel->SetSelectedItem(_fileGridView->GetSelectedItem());
    int landed = _viewModel->GetSelectedItem();
    if (landed >= 0 && landed < count)
    {
        char toastBuf[24];
        mini_snprintf(toastBuf, sizeof(toastBuf), "Jump: %c", getBucket(landed));
        _viewModel->GetRomBrowserController()->ShowToast(toastBuf);
    }
    gUiSoundService.Play(UiSound::Confirm);
}

void RomBrowserView::SelectRandomGame(FocusManager& focusManager)
{
    if (!_viewModel.IsValid() || !_fileGridView.IsValid())
        return;

    const auto& fim = _viewModel->GetFileInfoManager();
    int count = static_cast<int>(fim.GetItemCount());
    if (count == 0)
        return;

    int cur = _viewModel->GetSelectedItem();
    int firstNonFolder = -1;
    int nonFolderCount = 0;
    for (int i = 0; i < count; ++i)
    {
        if (fim.GetItem(i).GetFileType()->GetClassification() != FileTypeClassification::Folder)
        {
            if (firstNonFolder < 0)
                firstNonFolder = i;
            nonFolderCount++;
        }
    }

    int target = 0;
    if (nonFolderCount > 1)
    {
        u32 pick = gRandomGenerator->NextU32(static_cast<u32>(nonFolderCount));
        u32 seen = 0;
        for (int i = 0; i < count; ++i)
        {
            if (fim.GetItem(i).GetFileType()->GetClassification() != FileTypeClassification::Folder)
            {
                if (seen == pick)
                {
                    target = i;
                    break;
                }
                seen++;
            }
        }
        if (target == cur)
        {
            for (int step = 1; step < count; ++step)
            {
                int cand = (cur + step) % count;
                if (fim.GetItem(cand).GetFileType()->GetClassification() != FileTypeClassification::Folder)
                {
                    target = cand;
                    break;
                }
            }
        }
    }
    else if (nonFolderCount == 1)
    {
        target = firstNonFolder;
    }
    else
    {
        target = (count > 1)
            ? static_cast<int>(gRandomGenerator->NextU32(static_cast<u32>(count)))
            : 0;
        if (count > 1 && target == cur)
            target = (cur + 1) % count;
    }

    _fileGridView->SelectItem(target, focusManager);
    _viewModel->SetSelectedItem(_fileGridView->GetSelectedItem());
    _viewModel->GetRomBrowserController()->ShowToast("Surprise Pick!");
    gUiSoundService.Play(UiSound::FavoriteToggle);
}

void RomBrowserView::InitVram(const VramContext& vramContext)
{
    _fileRecyclerAdapter->InitVram(vramContext); // first initialize the shared vram for the items
    _fileGridView->SetAdapter(_fileRecyclerAdapter, _viewModel->GetSelectedItem()); // set the adapter of the recycler
    _fileGridView->InitVram(vramContext); // init the vram for the recycler and its items
}

void RomBrowserView::Update()
{
    if (_viewModel.IsValid() && _fileGridView.IsValid())
    {
        _fileGridView->SetReducedMotion(_viewModel->GetRomBrowserController()->GetAppSettings().reducedMotion);
    }
    _fileRecyclerAdapter->SetIconFrameCounter(_viewModel->GetIconFrameCounter());
    _fileGridView->Update();
    _viewModel->SetSelectedItem(_fileGridView->GetSelectedItem());
}

SharedPtr<View> RomBrowserView::MoveFocus(const SharedPtr<View>& currentFocus, FocusMoveDirection direction, View* source)
{
    if (!currentFocus)
    {
        return nullptr;
    }
    if (source == GetParent())
    {
        if (_isVertical)
        {
            if (direction == FocusMoveDirection::Right)
            {
                return _fileGridView->MoveFocus(currentFocus, direction, this);
            }
        }
        else
        {
            if (direction == FocusMoveDirection::Down)
            {
                return _fileGridView->MoveFocus(currentFocus, direction, this);
            }
        }
        return nullptr;
    }
    else if (source == _fileGridView.GetPointer())
    {
        return View::MoveFocus(currentFocus, direction, source);
    }
    return nullptr;
}
