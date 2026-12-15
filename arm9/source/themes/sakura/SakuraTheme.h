#pragma once
#include "romBrowser/Theme/Material/MaterialThemeFileIconFactory.h"
#include "romBrowser/Theme/Material/MaterialRomBrowserViewFactory.h"
#include "themes/DefaultFontRepository.h"
#include "themes/material/MaterialSubBackground.h"
#include "SakuraMainBackground.h"
#include "../Theme.h"

class SakuraTheme : public Theme
{
public:
    SakuraTheme(const TCHAR* folderName, const Rgb<8, 8, 8>& primaryColor, bool darkMode)
        : Theme(folderName, primaryColor, darkMode)
        , _themeFileIconFactory(&_materialColorScheme, &_fontRepository)
        , _romBrowserViewFactory(&_materialColorScheme, &_fontRepository) { }

    const IFontRepository* GetFontRepository() const override { return &_fontRepository; }
    const IThemeFileIconFactory* GetThemeFileIconFactory() const override { return &_themeFileIconFactory; }
    const IRomBrowserViewFactory* GetRomBrowserViewFactory() const override { return &_romBrowserViewFactory; }

    std::unique_ptr<IThemeBackground> CreateRomBrowserTopBackground() const override
    {
        return std::make_unique<MaterialSubBackground>(&_materialColorScheme);
    }

    std::unique_ptr<IThemeBackground> CreateRomBrowserBottomBackground() const override
    {
        return std::make_unique<SakuraMainBackground>(&_materialColorScheme);
    }

    void LoadRomBrowserResources(const VramContext& mainVramContext, const VramContext& subVramContext) override;

private:
    MaterialThemeFileIconFactory _themeFileIconFactory;
    MaterialRomBrowserViewFactory _romBrowserViewFactory;
    DefaultFontRepository _fontRepository;
};
