#pragma once
#include "bgm/IBgmService.h"
#include "bgm/UiSoundService.h"
#include "systemIpc.h"
#include "../IRomBrowserController.h"
#include "services/settings/RomBrowserDisplaySettings.h"

/// @brief View model for Display Settings and live Sakura Infinite customizer.
class DisplaySettingsViewModel
{
public:
    explicit DisplaySettingsViewModel(IRomBrowserController* romBrowserController)
        : _romBrowserController(romBrowserController)
        , _romBrowserDisplaySettings(_romBrowserController->GetRomBrowserDisplaySettings()) { }

    void SetBgmService(IBgmService* bgmService) { _bgmService = bgmService; }
    const AppSettings& GetAppSettings() const { return _romBrowserController->GetAppSettings(); }

    RomBrowserLayout GetRomBrowserDisplayMode() const
    {
        return _romBrowserController->GetRomBrowserDisplaySettings().layout;
    }

    void SetRomBrowserDisplayMode(RomBrowserLayout romBrowserDisplayMode)
    {
        _romBrowserDisplaySettings = _romBrowserController->GetRomBrowserDisplaySettings();
        if (_romBrowserDisplaySettings.layout != romBrowserDisplayMode)
        {
            _romBrowserDisplaySettings.layout = romBrowserDisplayMode;
            _romBrowserController->SetRomBrowserDisplaySettings(_romBrowserDisplaySettings);
            gUiSoundService.Play(UiSound::Confirm);
        }
    }

    RomBrowserSortMode GetRomBrowserSortMode() const
    {
        return _romBrowserController->GetRomBrowserDisplaySettings().sortMode;
    }

    void SetRomBrowserSortMode(RomBrowserSortMode romBrowserSortMode)
    {
        _romBrowserDisplaySettings = _romBrowserController->GetRomBrowserDisplaySettings();
        if (_romBrowserDisplaySettings.sortMode != romBrowserSortMode)
        {
            _romBrowserDisplaySettings.sortMode = romBrowserSortMode;
            _romBrowserController->SetRomBrowserDisplaySettings(_romBrowserDisplaySettings);
            gUiSoundService.Play(UiSound::Confirm);
        }
    }

    void CycleAccentPreset()
    {
        auto& s = _romBrowserController->GetMutableAppSettings();
        s.accentPreset = static_cast<u8>((s.accentPreset + 1) % 6);
        _romBrowserController->SaveSettingsAsync();
        _romBrowserController->NotifyThemeSettingsChanged();
        gUiSoundService.Play(UiSound::Confirm);
    }

    void CycleDarkModeOverride()
    {
        auto& s = _romBrowserController->GetMutableAppSettings();
        s.darkModeOverride = static_cast<u8>((s.darkModeOverride + 1) % 3);
        _romBrowserController->SaveSettingsAsync();
        _romBrowserController->NotifyThemeSettingsChanged();
        gUiSoundService.Play(UiSound::Confirm);
    }

    void CyclePetalDensity()
    {
        auto& s = _romBrowserController->GetMutableAppSettings();
        s.petalDensity = static_cast<u8>((s.petalDensity + 1) % 4);
        _romBrowserController->SaveSettingsAsync();
        _romBrowserController->NotifyThemeSettingsChanged();
        gUiSoundService.Play(UiSound::ScrollTick);
    }

    void CycleBacklight()
    {
        sys_cycleBacklightLevel();
        gUiSoundService.Play(UiSound::ScrollTick);
    }

    void ToggleUiSounds()
    {
        auto& s = _romBrowserController->GetMutableAppSettings();
        s.uiSoundsEnabled = !s.uiSoundsEnabled;
        gUiSoundService.SetEnabled(s.uiSoundsEnabled);
        _romBrowserController->SaveSettingsAsync();
        if (s.uiSoundsEnabled)
            gUiSoundService.Play(UiSound::Confirm);
    }

    void ToggleBgm()
    {
        auto& s = _romBrowserController->GetMutableAppSettings();
        s.bgmEnabled = !s.bgmEnabled;
        _romBrowserController->SaveSettingsAsync();
        if (_bgmService)
        {
            if (s.bgmEnabled)
                _bgmService->StartBgmFromConfig();
            else
                _bgmService->StopBgm();
        }
        gUiSoundService.Play(UiSound::Confirm);
    }

    void ToggleCleanFilenames()
    {
        auto& s = _romBrowserController->GetMutableAppSettings();
        s.cleanFilenames = !s.cleanFilenames;
        _romBrowserController->SaveSettingsAsync();
        _romBrowserController->SetRomBrowserDisplaySettings(s.romBrowserDisplaySettings);
        gUiSoundService.Play(UiSound::Confirm);
    }

    void ToggleShowCalendar()
    {
        auto& s = _romBrowserController->GetMutableAppSettings();
        s.showCalendar = !s.showCalendar;
        _romBrowserController->SaveSettingsAsync();
        _romBrowserController->NotifyThemeSettingsChanged();
        gUiSoundService.Play(UiSound::Confirm);
    }

    void ToggleKioskMode()
    {
        auto& s = _romBrowserController->GetMutableAppSettings();
        s.kioskMode = !s.kioskMode;
        _romBrowserController->SaveSettingsAsync();
        gUiSoundService.Play(UiSound::FavoriteToggle);
        if (s.kioskMode)
        {
            _romBrowserController->HideDisplaySettings();
        }
    }

    void Close()
    {
        _romBrowserController->HideDisplaySettings();
    }

    void GotoSettingsScreen()
    {
        _romBrowserController->GotoSettingsScreen();
    }

private:
    IRomBrowserController* _romBrowserController;
    IBgmService* _bgmService = nullptr;
    RomBrowserDisplaySettings _romBrowserDisplaySettings;
};
