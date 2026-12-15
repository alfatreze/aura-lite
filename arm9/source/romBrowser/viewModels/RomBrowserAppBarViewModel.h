#pragma once
#include "../IRomBrowserController.h"

/// @brief View model for the rom browser app bar
class RomBrowserAppBarViewModel
{
public:
    typedef void (*action_t)(void* arg);

    explicit RomBrowserAppBarViewModel(IRomBrowserController* romBrowserController)
        : _romBrowserController(romBrowserController) { }

    void NavigateUp()
    {
        _romBrowserController->NavigateUp();
    }

    void ShowDisplaySettings()
    {
        _romBrowserController->ShowDisplaySettings();
    }

    void ShowToolsHub()
    {
        _romBrowserController->ShowToolsHub();
    }

    void ShowSearch()
    {
        _romBrowserController->ShowSearch();
    }

    bool HasActiveSearch() const
    {
        const char* q = _romBrowserController->GetSearchQuery();
        return q && q[0] != 0;
    }

    void ToggleFavoritesView()
    {
        _romBrowserController->ToggleFavoritesView();
    }

    void ToggleRecentView()
    {
        _romBrowserController->ToggleRecentView();
    }

    void SetRandomGameCallback(action_t callback, void* arg)
    {
        _randomCallback = callback;
        _randomArg = arg;
    }

    void TriggerRandomGame()
    {
        if (_randomCallback)
            _randomCallback(_randomArg);
    }

    RomBrowserViewMode GetViewMode() const
    {
        return _romBrowserController->GetViewMode();
    }

    constexpr RomBrowserLayout GetRomBrowserLayout() const
    {
        return _romBrowserController->GetRomBrowserDisplaySettings().layout;
    }

private:
    IRomBrowserController* _romBrowserController;
    action_t _randomCallback = nullptr;
    void* _randomArg = nullptr;
};
