#pragma once
#include "core/mini-printf.h"
#include "bgm/IBgmService.h"
#include "bgm/UiSoundService.h"
#include "themes/sakura/SakuraColorPalette.h"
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
        s.accentPreset = static_cast<u8>((s.accentPreset + 1) % SakuraColorPalette::PRESET_COUNT);
        _romBrowserController->SaveSettingsAsync();
        _romBrowserController->SyncActiveProfileVisuals();
        _romBrowserController->NotifyThemeSettingsChanged();
        char msg[32];
        mini_snprintf(msg, sizeof(msg), "Accent: %s", SakuraColorPalette::PRESET_NAMES[s.accentPreset]);
        _romBrowserController->ShowToast(msg);
        gUiSoundService.Play(UiSound::Confirm);
    }

    void CycleDarkModeOverride()
    {
        auto& s = _romBrowserController->GetMutableAppSettings();
        s.darkModeOverride = static_cast<u8>((s.darkModeOverride + 1) % 3);
        _romBrowserController->SaveSettingsAsync();
        _romBrowserController->SyncActiveProfileVisuals();
        _romBrowserController->NotifyThemeSettingsChanged();
        char msg[32];
        mini_snprintf(msg, sizeof(msg), "Mode: %s", SakuraColorPalette::MODE_NAMES[s.darkModeOverride]);
        _romBrowserController->ShowToast(msg);
        gUiSoundService.Play(UiSound::Confirm);
    }

    void CyclePetalDensity()
    {
        auto& s = _romBrowserController->GetMutableAppSettings();
        s.petalDensity = static_cast<u8>((s.petalDensity + 1) % 4);
        _romBrowserController->SaveSettingsAsync();
        _romBrowserController->SyncActiveProfileVisuals();
        _romBrowserController->NotifyThemeSettingsChanged();
        char msg[32];
        mini_snprintf(msg, sizeof(msg), "Petals: %s", SakuraColorPalette::PETAL_NAMES[s.petalDensity]);
        _romBrowserController->ShowToast(msg);
        gUiSoundService.Play(UiSound::ScrollTick);
    }

    void CycleBackdropFx()
    {
        auto& s = _romBrowserController->GetMutableAppSettings();
        auto cur = AppSettings::ResolveDsBackdropFx(s.backdropFxId.GetString(), s.reducedMotion);
        auto next = static_cast<AppSettings::DsBackdropFxMode>((static_cast<u8>(cur) + 1) % 4);
        s.backdropFxId = AppSettings::DsBackdropFxId(next);
        if (next != AppSettings::DsBackdropFxMode::Calm)
            s.reducedMotion = false;
        _romBrowserController->SaveSettingsAsync();
        _romBrowserController->SyncActiveProfileVisuals();
        _romBrowserController->NotifyThemeSettingsChanged();
        char msg[32];
        mini_snprintf(msg, sizeof(msg), "Backdrop: %s", AppSettings::DsBackdropFxLabel(next));
        _romBrowserController->ShowToast(msg);
        gUiSoundService.Play(UiSound::Confirm);
    }

    void CycleBacklight()
    {
        u8 maxLvl = 3;
        u8 curLvl = sys_cycleBacklightLevel(&maxLvl);
        char msg[32];
        mini_snprintf(msg, sizeof(msg), "Brightness %u/%u", curLvl + 1, maxLvl + 1);
        _romBrowserController->ShowToast(msg);
        gUiSoundService.Play(UiSound::ScrollTick);
    }

    void ToggleUiSounds()
    {
        auto& s = _romBrowserController->GetMutableAppSettings();
        s.uiSoundsEnabled = !s.uiSoundsEnabled;
        gUiSoundService.SetEnabled(s.uiSoundsEnabled);
        _romBrowserController->SaveSettingsAsync();
        _romBrowserController->ShowToast(s.uiSoundsEnabled ? "UI SFX: On" : "UI SFX: Off");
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
        _romBrowserController->ShowToast(s.bgmEnabled ? "BGM: On" : "BGM: Off");
        gUiSoundService.Play(UiSound::Confirm);
    }

    void ToggleCleanFilenames()
    {
        auto& s = _romBrowserController->GetMutableAppSettings();
        s.cleanFilenames = !s.cleanFilenames;
        _romBrowserController->SaveSettingsAsync();
        _romBrowserController->SetRomBrowserDisplaySettings(s.romBrowserDisplaySettings);
        _romBrowserController->ShowToast(s.cleanFilenames ? "Clean Names: On" : "Clean Names: Off");
        gUiSoundService.Play(UiSound::Confirm);
    }

    void ToggleShowCalendar()
    {
        auto& s = _romBrowserController->GetMutableAppSettings();
        s.showCalendar = !s.showCalendar;
        _romBrowserController->SaveSettingsAsync();
        _romBrowserController->SyncActiveProfileVisuals();
        _romBrowserController->NotifyThemeSettingsChanged();
        _romBrowserController->ShowToast(s.showCalendar ? "Calendar: On" : "Calendar: Off");
        gUiSoundService.Play(UiSound::Confirm);
    }

    void ToggleKioskMode()
    {
        auto& s = _romBrowserController->GetMutableAppSettings();
        s.kioskMode = !s.kioskMode;
        _romBrowserController->SaveSettingsAsync();
        _romBrowserController->ShowToast(s.kioskMode ? "Kiosk ON (L+R+START)" : "Kiosk Lock: OFF");
        gUiSoundService.Play(UiSound::FavoriteToggle);
        if (s.kioskMode)
        {
            _romBrowserController->HideDisplaySettings();
        }
    }

    void CycleGridZoom()
    {
        _romBrowserController->StepGridZoom(0);
    }

    void CycleThemeShuffle()
    {
        auto& s = _romBrowserController->GetMutableAppSettings();
        s.themeShuffleMode = static_cast<u8>((s.themeShuffleMode + 1) % 3);
        _romBrowserController->SaveSettingsAsync();
        char msg[32];
        mini_snprintf(msg, sizeof(msg), "Shuffle: %s", SakuraColorPalette::SHUFFLE_NAMES[s.themeShuffleMode]);
        _romBrowserController->ShowToast(msg);
        gUiSoundService.Play(UiSound::Confirm);
    }

    void ToggleGiftWrapMode()
    {
        auto& s = _romBrowserController->GetMutableAppSettings();
        s.giftWrapMode = !s.giftWrapMode;
        _romBrowserController->SaveSettingsAsync();
        _romBrowserController->SyncActiveProfileVisuals();
        _romBrowserController->NotifyThemeSettingsChanged();
        _romBrowserController->ShowToast(s.giftWrapMode ? "Gift Wrap: ON" : "Gift Wrap: OFF");
        gUiSoundService.Play(UiSound::FavoriteToggle);
    }

    void OpenGameNotes()
    {
        _romBrowserController->OpenGameNotes(nullptr);
    }

    void OpenActivityLog()
    {
        _romBrowserController->OpenActivityLog();
    }

    const char* GetActiveProfileName() const
    {
        return _romBrowserController->GetActiveProfile().displayName.c_str();
    }

    size_t GetProfileCount() const
    {
        return _romBrowserController->GetProfileCount();
    }

    bool NextProfileRequiresPin() const
    {
        return _romBrowserController->NextProfileRequiresPin();
    }

    const char* GetNextProfileName() const
    {
        return _romBrowserController->GetNextProfileName();
    }

    const char* GetNextProfileUid() const
    {
        return _romBrowserController->GetNextProfileUid();
    }

    bool CycleProfile()
    {
        return _romBrowserController->CycleProfile();
    }

    bool SwitchProfileWithPin(const char* uid8, const char* pinAttempt)
    {
        return _romBrowserController->SwitchProfile(uid8, pinAttempt);
    }

    void ShowToast(const char* text)
    {
        _romBrowserController->ShowToast(text);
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
