#include "common.h"
#include <string.h>
#include <nds/arm9/cache.h>
#include "../viewModels/RomBrowserAppBarViewModel.h"
#include "gui/GraphicsContext.h"
#include "gui/VramContext.h"
#include "backIcon.h"
#include "settingsIcon.h"
#include "heartIcon.h"
#include "recentIcon.h"
#include "gui/IVramManager.h"
#include "../DisplayMode/RomBrowserDisplayMode.h"
#include "RomBrowserAppBarView.h"

namespace
{
    void setIconPx(u8* tiles, int x, int y, u8 val)
    {
        if (x < 0 || x >= 16 || y < 0 || y >= 16)
            return;
        int tx = x >> 3;
        int ty = y >> 3;
        int lx = x & 7;
        int ly = y & 7;
        int idx = (ty * 2 + tx) * 32 + ly * 4 + (lx >> 1);
        if (lx & 1)
            tiles[idx] = static_cast<u8>((tiles[idx] & 0x0F) | ((val & 0x0F) << 4));
        else
            tiles[idx] = static_cast<u8>((tiles[idx] & 0xF0) | (val & 0x0F));
    }

    // Crisp 16x16 magnifying glass search glyph (ring + 45-deg handle)
    void buildSearchGlassTiles(u8* tiles)
    {
        memset(tiles, 0, 128);
        static constexpr const char* kBmp[16] = {
            "................",
            "................",
            "....11111.......",
            "...11...11......",
            "..11.....11.....",
            "..1.......1.....",
            "..1.......1.....",
            "..11.....11.....",
            "...11...11......",
            "....111111......",
            ".........111....",
            "..........111...",
            "...........111..",
            "............11..",
            "................",
            "................",
        };
        for (int y = 0; y < 16; ++y)
            for (int x = 0; x < 16; ++x)
                if (kBmp[y][x] == '1')
                    setIconPx(tiles, x, y, 15);
    }

    // Crisp 16x16 2x2 rounded bento / sparkle hub icon for Tools Hub
    void buildToolsHubTiles(u8* tiles)
    {
        memset(tiles, 0, 128);
        static constexpr const char* kBmp[16] = {
            "................",
            "................",
            "..1111...1111...",
            "..1111...1111...",
            "..1111...1111...",
            "..1111...1111...",
            "................",
            "................",
            "...........1....",
            "..1111....111...",
            "..1111...11111..",
            "..1111....111...",
            "..1111.....1....",
            "................",
            "................",
            "................",
        };
        for (int y = 0; y < 16; ++y)
            for (int x = 0; x < 16; ++x)
                if (kBmp[y][x] == '1')
                    setIconPx(tiles, x, y, 15);
    }
}

RomBrowserAppBarView::RomBrowserAppBarView(
    RomBrowserAppBarViewModel* viewModel, const RomBrowserDisplayMode& displayMode,
    const IRomBrowserViewFactory* romBrowserViewFactory)
    : _viewModel(viewModel)
{
    _appBarView = displayMode.CreateAppBarView(romBrowserViewFactory, 3, 3);
    AddChildTail(_appBarView.GetPointer());

    _appBarView->SetButtonAction(APP_BAR_BUTTON_BACK, [] (IconButtonView* sender, void* arg)
    {
        (void)sender;
        ((RomBrowserAppBarViewModel*)arg)->NavigateUp();
    }, _viewModel);
    _appBarView->SetButtonAction(APP_BAR_BUTTON_FAVORITE, [] (IconButtonView* sender, void* arg)
    {
        (void)sender;
        ((RomBrowserAppBarViewModel*)arg)->ToggleFavoritesView();
    }, _viewModel);
    _appBarView->SetButtonAction(APP_BAR_BUTTON_RECENT, [] (IconButtonView* sender, void* arg)
    {
        (void)sender;
        ((RomBrowserAppBarViewModel*)arg)->ToggleRecentView();
    }, _viewModel);
    _appBarView->SetButtonAction(APP_BAR_BUTTON_SEARCH, [] (IconButtonView* sender, void* arg)
    {
        (void)sender;
        ((RomBrowserAppBarViewModel*)arg)->ShowSearch();
    }, _viewModel);
    _appBarView->SetButtonAction(APP_BAR_BUTTON_TOOLS, [] (IconButtonView* sender, void* arg)
    {
        (void)sender;
        ((RomBrowserAppBarViewModel*)arg)->ShowToolsHub();
    }, _viewModel);
    _appBarView->SetButtonAction(APP_BAR_BUTTON_DISPLAY_SETTINGS, [] (IconButtonView* sender, void* arg)
    {
        (void)sender;
        ((RomBrowserAppBarViewModel*)arg)->ShowDisplaySettings();
    }, _viewModel);
}

void RomBrowserAppBarView::InitVram(const VramContext& vramContext)
{
    ViewContainer::InitVram(vramContext);

    const auto objVramManager = vramContext.GetObjVramManager();
    if (objVramManager)
    {
        auto load = [&objVramManager] (const unsigned int* tiles, u32 len) -> u32
        {
            u32 off = objVramManager->Alloc(len);
            dma_ntrCopy32(3, tiles, objVramManager->GetVramAddress(off), len);
            return off;
        };

        _appBarView->SetButtonIcon(APP_BAR_BUTTON_BACK, load(backIconTiles, backIconTilesLen));
        _appBarView->SetButtonIcon(APP_BAR_BUTTON_FAVORITE, load(heartIconTiles, heartIconTilesLen));
        _appBarView->SetButtonIcon(APP_BAR_BUTTON_RECENT, load(recentIconTiles, recentIconTilesLen));

        alignas(32) unsigned int searchTiles[128 / 4];
        buildSearchGlassTiles(reinterpret_cast<u8*>(searchTiles));
        u32 searchOff = objVramManager->Alloc(sizeof(searchTiles));
        CopyCpu32ToVram(searchTiles, objVramManager->GetVramAddress(searchOff), sizeof(searchTiles));
        _appBarView->SetButtonIcon(APP_BAR_BUTTON_SEARCH, searchOff);

        alignas(32) unsigned int toolsTiles[128 / 4];
        buildToolsHubTiles(reinterpret_cast<u8*>(toolsTiles));
        u32 toolsOff = objVramManager->Alloc(sizeof(toolsTiles));
        CopyCpu32ToVram(toolsTiles, objVramManager->GetVramAddress(toolsOff), sizeof(toolsTiles));
        _appBarView->SetButtonIcon(APP_BAR_BUTTON_TOOLS, toolsOff);

        _appBarView->SetButtonIcon(APP_BAR_BUTTON_DISPLAY_SETTINGS, load(settingsIconTiles, settingsIconTilesLen));
    }
}

void RomBrowserAppBarView::Update()
{
    auto viewMode = _viewModel->GetViewMode();
    _appBarView->SetButtonState(APP_BAR_BUTTON_FAVORITE,
        viewMode == RomBrowserViewMode::Favorites
            ? IconButtonView::State::ToggleSelected
            : IconButtonView::State::ToggleUnselected);
    _appBarView->SetButtonState(APP_BAR_BUTTON_RECENT,
        viewMode == RomBrowserViewMode::Recent
            ? IconButtonView::State::ToggleSelected
            : IconButtonView::State::ToggleUnselected);
    _appBarView->SetButtonState(APP_BAR_BUTTON_SEARCH,
        _viewModel->HasActiveSearch()
            ? IconButtonView::State::ToggleSelected
            : IconButtonView::State::ToggleUnselected);
    ViewContainer::Update();
}

SharedPtr<View> RomBrowserAppBarView::MoveFocus(const SharedPtr<View>& currentFocus, FocusMoveDirection direction, View* source)
{
    if (!currentFocus)
    {
        return nullptr;
    }
    if (source == _appBarView.GetPointer())
    {
        return View::MoveFocus(currentFocus, direction, source);
    }
    else if (source == GetParent())
    {
        return _appBarView->MoveFocus(currentFocus, direction, this);
    }
    return nullptr;
}
