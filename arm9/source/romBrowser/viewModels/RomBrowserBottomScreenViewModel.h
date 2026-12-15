#pragma once
#include "core/SharedPtr.h"
#include "../RomBrowserController.h"
#include "RomBrowserViewModel.h"
#include "RomBrowserAppBarViewModel.h"

class ICoverRepository;

/// @brief View model for the rom browser bottom screen
class RomBrowserBottomScreenViewModel
{
public:
    RomBrowserBottomScreenViewModel(IRomBrowserController* romBrowserController)
        : _romBrowserController(romBrowserController)
        , _romBrowserAppBarViewModel(romBrowserController) { }

    bool IsRomBrowserVisible() const
    {
        auto state = _romBrowserController->GetStateMachine().GetCurrentState();
        return state == RomBrowserState::Browser
            || state == RomBrowserState::GameInfo
            || state == RomBrowserState::Cheats
            || state == RomBrowserState::Search
            || state == RomBrowserState::DisplaySettings
            || state == RomBrowserState::ToolsHub
            || state == RomBrowserState::Launching
            || state == RomBrowserState::GoingToSettingsScreen;
    }

    const SharedPtr<RomBrowserViewModel>& GetRomBrowserViewModel()
    {
        return _romBrowserController->GetRomBrowserViewModel();
    }

    RomBrowserAppBarViewModel* GetRomBrowserAppBarViewModel()
    {
        return &_romBrowserAppBarViewModel;
    }

    void NavigateUp()
    {
        _romBrowserController->NavigateUp();
    }

    void ShowDisplaySettings()
    {
        _romBrowserController->ShowDisplaySettings();
    }

    void ShowSearch()
    {
        _romBrowserController->ShowSearch();
    }

    void CycleLayout()
    {
        _romBrowserController->CycleLayout();
    }

    void StepGridZoom(int delta)
    {
        _romBrowserController->StepGridZoom(delta);
    }

    void ShuffleThemeNow()
    {
        _romBrowserController->ShuffleThemeNow();
    }

    void OpenActivityLog()
    {
        _romBrowserController->OpenActivityLog();
    }

    bool LaunchMultiShellSwitcher()
    {
        return _romBrowserController->LaunchMultiShellSwitcher();
    }

    void OpenSelectedGameNotes()
    {
        const FileInfo* ctx = nullptr;
        const auto& vm = _romBrowserController->GetRomBrowserViewModel();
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
        _romBrowserController->OpenGameNotes(ctx);
    }

    bool IsKioskMode() const
    {
        return _romBrowserController->GetAppSettings().kioskMode;
    }

    void ToggleSelectedFavorite()
    {
        const auto& vm = _romBrowserController->GetRomBrowserViewModel();
        if (vm.IsValid())
        {
            int sel = vm->GetSelectedItem();
            if (sel >= 0 && (u32)sel < vm->GetFileInfoManager().GetItemCount())
            {
                _romBrowserController->ToggleFavorite(vm->GetFileInfoManager().GetItem(sel));
            }
        }
    }

    void ShowSelectedGameInfo()
    {
        const auto& vm = _romBrowserController->GetRomBrowserViewModel();
        if (vm.IsValid())
        {
            int sel = vm->GetSelectedItem();
            if (sel >= 0 && (u32)sel < vm->GetFileInfoManager().GetItemCount())
            {
                _romBrowserController->ShowGameInfo(vm->GetFileInfoManager().GetItem(sel));
            }
        }
    }

    bool HasSelectedItem() const
    {
        const auto& vm = _romBrowserController->GetRomBrowserViewModel();
        if (!vm.IsValid())
            return false;
        int sel = vm->GetSelectedItem();
        return sel >= 0 && (u32)sel < vm->GetFileInfoManager().GetItemCount();
    }

    const char* GetSelectedPrimaryActionLabel() const
    {
        const auto& vm = _romBrowserController->GetRomBrowserViewModel();
        if (!vm.IsValid())
            return "Play";
        int sel = vm->GetSelectedItem();
        if (sel < 0 || (u32)sel >= vm->GetFileInfoManager().GetItemCount())
            return "Play";
        const auto& item = vm->GetFileInfoManager().GetItem(sel);
        if (_romBrowserController->IsGameGiftWrapped(item))
            return "Unwrap";
        auto cls = item.GetFileType()->GetClassification();
        if (cls == FileTypeClassification::Folder)
            return "Open";
        const char* sn = item.GetFileType()->GetShortName();
        if (sn && (strcmp(sn, "TXT") == 0 || strcmp(sn, "BMP") == 0 || strcmp(sn, "IMG") == 0))
            return "View";
        return "Play";
    }

    void LaunchSelected()
    {
        const auto& vm = _romBrowserController->GetRomBrowserViewModel();
        if (!vm.IsValid())
            return;
        int sel = vm->GetSelectedItem();
        if (sel < 0 || (u32)sel >= vm->GetFileInfoManager().GetItemCount())
            return;
        const auto& item = vm->GetFileInfoManager().GetItem(sel);
        if (item.GetFileType()->GetClassification() == FileTypeClassification::Folder)
            _romBrowserController->NavigateToPath(item.GetFileName());
        else
            _romBrowserController->LaunchFile(item);
    }

    bool IsKioskModeOrSelectedFolder() const
    {
        return _romBrowserController->GetAppSettings().kioskMode;
    }

private:
    IRomBrowserController* _romBrowserController;
    RomBrowserAppBarViewModel _romBrowserAppBarViewModel;
};
