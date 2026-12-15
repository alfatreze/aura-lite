#include "common.h"
#include "../viewModels/RomBrowserAppBarViewModel.h"
#include "gui/GraphicsContext.h"
#include "gui/VramContext.h"
#include "backIcon.h"
#include "settingsIcon.h"
#include "heartIcon.h"
#include "recentIcon.h"
#include "gamesIcon.h"
#include "listIcon.h"
#include "gui/IVramManager.h"
#include "../DisplayMode/RomBrowserDisplayMode.h"
#include "RomBrowserAppBarView.h"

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
    _appBarView->SetButtonAction(APP_BAR_BUTTON_RANDOM, [] (IconButtonView* sender, void* arg)
    {
        (void)sender;
        ((RomBrowserAppBarViewModel*)arg)->TriggerRandomGame();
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
        _appBarView->SetButtonIcon(APP_BAR_BUTTON_SEARCH, load(listIconTiles, listIconTilesLen));
        _appBarView->SetButtonIcon(APP_BAR_BUTTON_RANDOM, load(gamesIconTiles, gamesIconTilesLen));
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
