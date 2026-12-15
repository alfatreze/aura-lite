#include "common.h"
#include "../FileInfoManager.h"
#include "../IRomBrowserController.h"
#include "core/StringUtil.h"
#include "core/task/TaskQueue.h"
#include "../views/BannerListItemView.h"
#include "../Theme/IRomBrowserViewFactory.h"
#include "../Theme/IThemeFileIconFactory.h"
#include "romBrowser/viewModels/RomBrowserItemViewModel.h"
#include "BannerListFileRecyclerAdapter.h"

void BannerListFileRecyclerAdapter::GetViewSize(int& width, int& height) const
{
    width = 203;
    height = 44;
}

SharedPtr<View> BannerListFileRecyclerAdapter::CreateView() const
{
    return _romBrowserViewFactory->CreateBannerListItemView(
        std::make_unique<RomBrowserItemViewModel>(_romBrowserController), _vblankTextureLoader);
}

void BannerListFileRecyclerAdapter::BindView(SharedPtr<View> view, int index) const
{
    auto listItemView = static_cast<BannerListItemView*>(view.GetPointer());
    listItemView->SetGraphics(_bannerListItemViewGraphics);
    FileRecyclerAdapter::BindView(view, index);
}

TaskResult<void> BannerListFileRecyclerAdapter::BindView(SharedPtr<View> view, int index,
    const InternalFileInfo* internalFileInfo, const vu8& cancelRequested) const
{
    auto listItemView = static_cast<BannerListItemView*>(view.GetPointer());
    listItemView->GetViewModel().SetIndex(index);
    const auto& fileInfo = _fileInfoManager->GetItem(index);
    listItemView->SetFavorite(_romBrowserController && _romBrowserController->IsFavorite(fileInfo));
    std::unique_ptr<FileIcon> icon;
    bool wrapped = _romBrowserController && _romBrowserController->IsGameGiftWrapped(fileInfo);
    if (wrapped)
    {
        icon = _themeFileIconFactory->CreateGiftIcon();
    }
    if (wrapped && icon)
    {
        listItemView->SetGameTitle(u"New Gift!\nTap or Press A to Unwrap");
    }
    else
    {
        bool fileNameAsTitle = true;
        if (internalFileInfo)
        {
            const char16_t* gameTitle = internalFileInfo->GetGameTitle();
            if (gameTitle && gameTitle[0] != 0)
            {
                listItemView->SetGameTitle(gameTitle);
                fileNameAsTitle = false;
            }
        }
        if (fileNameAsTitle && _romBrowserController->GetAppSettings().cleanFilenames &&
            fileInfo.GetFileType()->GetClassification() != FileTypeClassification::Folder)
        {
            char cleanName[128];
            StringUtil::CleanRomDisplayName(cleanName, fileInfo.GetFileName(), sizeof(cleanName));
            listItemView->SetFileName(cleanName, true);
        }
        else
        {
            listItemView->SetFileName(fileInfo.GetFileName(), fileNameAsTitle);
        }
    }
    if (!icon)
    {
        icon = internalFileInfo ? internalFileInfo->CreateGameIcon() : nullptr;
    }
    if (!icon)
    {
        icon = fileInfo.GetFileType()->CreateFileIcon("", _themeFileIconFactory);
    }
    if (icon != nullptr)
    {
        if (cancelRequested)
        {
            icon.reset();
            _fileInfoManager->ReleaseFileInfo(index);
            return TaskResult<void>::Canceled();
        }
        icon->SetAnimFrame(_iconFrameCounter);
        listItemView->SetIcon(std::move(icon));
        listItemView->UploadIconGraphics();
        if (cancelRequested)
        {
            listItemView->SetIcon(nullptr);
            _fileInfoManager->ReleaseFileInfo(index);
            return TaskResult<void>::Canceled();
        }
    }
    return TaskResult<void>::Completed();
}

void BannerListFileRecyclerAdapter::SetQueueTask(const SharedPtr<View>& view, QueueTask<void> queueTask) const
{
    auto listItemView = static_cast<BannerListItemView*>(view.GetPointer());
    listItemView->GetViewModel().SetQueueTask(std::move(queueTask));
}

void BannerListFileRecyclerAdapter::ReleaseView(SharedPtr<View> view, int index) const
{
    LOG_DEBUG("Releasing %d\n", index);
    auto listItemView = static_cast<BannerListItemView*>(view.GetPointer());
    listItemView->SetIcon(nullptr);
    listItemView->SetGameTitle(u"");
    listItemView->GetViewModel().SetIndex(-1);
    listItemView->GetViewModel().CancelQueueTask();
    _fileInfoManager->ReleaseFileInfo(index);
}

void BannerListFileRecyclerAdapter::InitVram(const VramContext& vramContext)
{
    _bannerListItemViewGraphics = _romBrowserViewFactory->UploadBannerListItemViewGraphics(vramContext);
}
