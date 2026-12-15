#include "common.h"
#include <algorithm>
#include <string.h>
#include <libtwl/dma/dmaNitro.h>
#include "core/mini-printf.h"
#include "core/math/RgbMixer.h"
#include "gui/GraphicsContext.h"
#include "gui/IVramManager.h"
#include "gui/OamBuilder.h"
#include "gui/VramContext.h"
#include "gui/input/InputProvider.h"
#include "gui/palette/GradientPalette.h"
#include "themes/IFontRepository.h"
#include "themes/material/MaterialColorScheme.h"
#include "romBrowser/IRomBrowserController.h"
#include "romBrowser/FileInfoManager.h"
#include "romBrowser/FileType/Nds/NdsFileType.h"
#include "romBrowser/Theme/IThemeFileIconFactory.h"
#include "romBrowser/viewModels/RomBrowserViewModel.h"
#include "cheatSelector.h"
#include "smallHeartIcon.h"
#include "smallHeartIconFilled.h"
#include "GameContextDrawerView.h"

namespace
{
    constexpr int HEADER_ICON_X = 10;
    constexpr int HEADER_ICON_Y = 12;
    constexpr int TITLE_X = 48;
    constexpr int TITLE_Y = 12;
    constexpr int META_X = 48;
    constexpr int META_Y = 29;
    constexpr int FILENAME_X = 10;
    constexpr int FILENAME_Y = 48;
    constexpr int ACTIONS_X = 8;
    constexpr int ACTIONS_START_Y = 72;
    constexpr int ACTIONS_PITCH_Y = 26;
}

GameContextDrawerView::ActionRowView::ActionRowView(
    const MaterialColorScheme* materialColorScheme, const IFontRepository* fontRepository)
    : _label(Label2DView::CreateShared(118, 16, 48, fontRepository->GetFont(FontType::Medium10)))
    , _materialColorScheme(materialColorScheme)
{
    _label->SetEllipsisStyle(LabelView::EllipsisStyle::Ellipsis);
}

void GameContextDrawerView::ActionRowView::InitVram(const VramContext& vramContext)
{
    _label->InitVram(vramContext);
}

void GameContextDrawerView::ActionRowView::Update()
{
    _label->SetPosition(_position.x + (_iconVramOffset != 0xFFFFFFFF ? 26 : 10), _position.y + 4);
    _label->Update();
}

void GameContextDrawerView::ActionRowView::Draw(GraphicsContext& graphicsContext)
{
    if (!graphicsContext.IsVisible(GetBounds()))
        return;

    auto backColor = _materialColorScheme->GetColor(md::sys::color::surfaceContainerLow);
    bool highlighted = IsFocused() || _penDown;
    if (highlighted)
    {
        backColor = RgbMixer::Lerp(backColor, _materialColorScheme->primary, 18, 100);

        u32 selectorPalRow = graphicsContext.GetPaletteManager().AllocRow(
            GradientPalette(backColor, backColor), _position.y, _position.y + 24);
        auto selectorOams = graphicsContext.GetOamManager().AllocOams(3);
        OamBuilder::OamWithSize<64, 32>(_position.x, _position.y, _selectorVramOffset >> 7)
            .WithPalette16(selectorPalRow)
            .WithPriority(graphicsContext.GetPriority())
            .Build(selectorOams[0]);
        OamBuilder::OamWithSize<64, 32>(_position.x + 64, _position.y, _selectorVramOffset >> 7)
            .WithPalette16(selectorPalRow)
            .WithPriority(graphicsContext.GetPriority())
            .Build(selectorOams[1]);
        OamBuilder::OamWithSize<64, 32>(_position.x + 88, _position.y, _selectorVramOffset >> 7)
            .WithPalette16(selectorPalRow)
            .WithPriority(graphicsContext.GetPriority())
            .Build(selectorOams[2]);
    }

    _label->SetBackgroundColor(backColor);
    _label->SetForegroundColor(highlighted ? _materialColorScheme->onSurface : _materialColorScheme->onSurfaceVariant);
    _label->Draw(graphicsContext);

    if (_iconVramOffset != 0xFFFFFFFF)
    {
        u32 iconPalRow = graphicsContext.GetPaletteManager().AllocRow(
            GradientPalette(backColor, _materialColorScheme->primary),
            _position.y + 4, _position.y + 20);
        auto iconOam = graphicsContext.GetOamManager().AllocOams(1);
        OamBuilder::OamWithSize<16, 16>(_position.x + 6, _position.y + 4, _iconVramOffset >> 7)
            .WithPalette16(iconPalRow)
            .WithPriority(graphicsContext.GetPriority())
            .Build(iconOam[0]);
    }
}

void GameContextDrawerView::ActionRowView::VBlank()
{
    _label->VBlank();
}

bool GameContextDrawerView::ActionRowView::HandleInput(const InputProvider& inputProvider, FocusManager& focusManager)
{
    if (inputProvider.Triggered(InputKey::A))
    {
        if (_action)
            _action(_actionArg);
        return true;
    }
    return View::HandleInput(inputProvider, focusManager);
}

void GameContextDrawerView::ActionRowView::HandlePenDown(const Point& touchPoint, FocusManager& focusManager)
{
    if (GetBounds().Contains(touchPoint))
        _penDown = true;
}

void GameContextDrawerView::ActionRowView::HandlePenMove(const Point& touchPoint, FocusManager& focusManager)
{
    if (!GetBounds().Contains(touchPoint))
        _penDown = false;
}

void GameContextDrawerView::ActionRowView::HandlePenUp(const Point& lastTouchPoint, FocusManager& focusManager)
{
    if (_penDown && GetBounds().Contains(lastTouchPoint))
    {
        focusManager.Focus(SharedFromThis());
        if (_action)
            _action(_actionArg);
    }
    _penDown = false;
}

GameContextDrawerView::GameContextDrawerView(
    const FileInfo& fileInfo,
    IRomBrowserController* romBrowserController,
    const IThemeFileIconFactory* themeFileIconFactory,
    const MaterialColorScheme* materialColorScheme,
    const IFontRepository* fontRepository)
    : _fileInfo(fileInfo)
    , _romBrowserController(romBrowserController)
    , _themeFileIconFactory(themeFileIconFactory)
    , _materialColorScheme(materialColorScheme)
    , _titleLabel(Label2DView::CreateShared(112, 16, 96, fontRepository->GetFont(FontType::Medium10)))
    , _metaLabel(Label2DView::CreateShared(112, 16, 48, fontRepository->GetFont(FontType::Medium7_5)))
    , _fileNameLabel(Label2DView::CreateShared(148, 16, 128, fontRepository->GetFont(FontType::Medium7_5)))
{
    _titleLabel->SetEllipsisStyle(LabelView::EllipsisStyle::Ellipsis);
    _metaLabel->SetEllipsisStyle(LabelView::EllipsisStyle::Ellipsis);
    _fileNameLabel->SetEllipsisStyle(LabelView::EllipsisStyle::Marquee);

    AddChildTail(_titleLabel.GetPointer());
    AddChildTail(_metaLabel.GetPointer());
    AddChildTail(_fileNameLabel.GetPointer());

    const InternalFileInfo* internalInfo = nullptr;
    const auto& vm = _romBrowserController->GetRomBrowserViewModel();
    if (vm.IsValid())
    {
        int sel = vm->GetSelectedItem();
        if (sel >= 0 && vm->GetFileInfoManager().IsFileInfoLoaded(sel))
        {
            const auto& item = vm->GetFileInfoManager().GetItem(sel);
            if (strcmp(item.GetFileName(), _fileInfo.GetFileName()) == 0)
                internalInfo = vm->GetFileInfoManager().GetInternalFileInfo(sel);
        }
    }

    const char16_t* gameTitle = internalInfo ? internalInfo->GetGameTitle() : nullptr;
    if (gameTitle && gameTitle[0] != 0)
    {
        u32 len = 0;
        while (gameTitle[len] != 0 && gameTitle[len] != u'\n')
            len++;
        _titleLabel->SetText(gameTitle, len);
    }
    else
    {
        _titleLabel->SetText(_fileInfo.GetFileName());
    }

    _fileNameLabel->SetText(_fileInfo.GetFileName());

    bool isFolder = _fileInfo.GetFileType()->GetClassification() == FileTypeClassification::Folder;
    char metaBuf[48];
    if (isFolder)
    {
        mini_snprintf(metaBuf, sizeof(metaBuf), "FOLDER");
    }
    else
    {
        u32 size = _fileInfo.GetFileSize();
        const char* gameCode = internalInfo ? internalInfo->GetGameCode() : nullptr;
        char sizeBuf[20];
        if (size >= 1024 * 1024)
        {
            u32 tenths = (u32)(((u64)size * 10) / (1024 * 1024));
            mini_snprintf(sizeBuf, sizeof(sizeBuf), "%u.%u MB", tenths / 10, tenths % 10);
        }
        else
        {
            u32 kb = std::max((u32)1, size / 1024);
            mini_snprintf(sizeBuf, sizeof(sizeBuf), "%u KB", kb);
        }

        if (gameCode && gameCode[0] != 0)
        {
            mini_snprintf(metaBuf, sizeof(metaBuf), "%.4s - %s", gameCode, sizeBuf);
        }
        else
        {
            mini_snprintf(metaBuf, sizeof(metaBuf), "%s - %s", _fileInfo.GetFileType()->GetShortName(), sizeBuf);
        }
    }
    _metaLabel->SetText(metaBuf);

    _icon = internalInfo ? internalInfo->CreateGameIcon() : nullptr;
    if (!_icon)
    {
        _icon = _fileInfo.GetFileType()->CreateFileIcon(_fileInfo.GetFileName(), _themeFileIconFactory);
    }

    // Row 0: Launch / Open Folder
    {
        auto row = ActionRowView::CreateShared(_materialColorScheme, fontRepository);
        row->SetText(isFolder ? "Open Folder" : "Launch");
        row->SetAction([] (void* arg)
        {
            auto* self = static_cast<GameContextDrawerView*>(arg);
            if (self->_fileInfo.GetFileType()->GetClassification() == FileTypeClassification::Folder)
                self->_romBrowserController->NavigateToPath(self->_fileInfo.GetFileName());
            else
                self->_romBrowserController->LaunchFile(self->_fileInfo);
        }, this);
        AddChildTail(row.GetPointer());
        _actionRows[_actionCount++] = std::move(row);
    }

    // Row 1: Cheats (NDS files)
    if (_fileInfo.GetFileType() == &NdsFileType::sInstance)
    {
        auto row = ActionRowView::CreateShared(_materialColorScheme, fontRepository);
        row->SetText("Cheats");
        row->SetAction([] (void* arg)
        {
            auto* self = static_cast<GameContextDrawerView*>(arg);
            self->_romBrowserController->ShowCheats(self->_fileInfo);
        }, this);
        AddChildTail(row.GetPointer());
        _actionRows[_actionCount++] = std::move(row);
    }

    // Row 2: Favorite toggle (non-folders)
    if (!isFolder)
    {
        auto row = ActionRowView::CreateShared(_materialColorScheme, fontRepository);
        _favoriteRowIdx = _actionCount;
        row->SetAction([] (void* arg)
        {
            auto* self = static_cast<GameContextDrawerView*>(arg);
            self->_romBrowserController->ToggleFavorite(self->_fileInfo);
            self->UpdateFavoriteRowState();
        }, this);
        AddChildTail(row.GetPointer());
        _actionRows[_actionCount++] = std::move(row);
    }

    // Row 3: Display & Themes
    {
        auto row = ActionRowView::CreateShared(_materialColorScheme, fontRepository);
        row->SetText("Display & Themes");
        row->SetAction([] (void* arg)
        {
            auto* self = static_cast<GameContextDrawerView*>(arg);
            self->_romBrowserController->ShowDisplaySettings();
        }, this);
        AddChildTail(row.GetPointer());
        _actionRows[_actionCount++] = std::move(row);
    }

    UpdateFavoriteRowState();
}

void GameContextDrawerView::UpdateFavoriteRowState()
{
    if (_favoriteRowIdx < 0)
        return;

    bool isFav = _romBrowserController->IsFavorite(_fileInfo);
    _actionRows[_favoriteRowIdx]->SetText(isFav ? "Favorited" : "Add Favorite");
    if (_heartFilledVramOffset != 0 || _heartOutlineVramOffset != 0)
    {
        _actionRows[_favoriteRowIdx]->SetIconVramOffset(
            isFav ? _heartFilledVramOffset : _heartOutlineVramOffset);
    }
}

u32 GameContextDrawerView::LoadTiles(IVramManager& vramManager, const unsigned int* tiles, u32 tilesLen)
{
    u32 offset = vramManager.Alloc(tilesLen);
    dma_ntrCopy32(3, tiles, vramManager.GetVramAddress(offset), tilesLen);
    return offset;
}

void GameContextDrawerView::InitVram(const VramContext& vramContext)
{
    DialogView::InitVram(vramContext);

    const auto objVramManager = vramContext.GetObjVramManager();
    if (objVramManager)
    {
        if (_icon)
        {
            u32 iconOffset = objVramManager->Alloc(FILE_ICON_VRAM_SIZE);
            _icon->SetVramAddress(objVramManager->GetVramAddress(iconOffset), iconOffset);
            _icon->UploadGraphics();
        }

        u32 selectorOffset = LoadTiles(*objVramManager, cheatSelectorTiles, cheatSelectorTilesLen);
        _heartOutlineVramOffset = LoadTiles(*objVramManager, smallHeartIconTiles, smallHeartIconTilesLen);
        _heartFilledVramOffset = LoadTiles(*objVramManager, smallHeartIconFilledTiles, smallHeartIconFilledTilesLen);

        for (int i = 0; i < _actionCount; i++)
        {
            _actionRows[i]->SetSelectorVramOffset(selectorOffset);
        }
        UpdateFavoriteRowState();
    }
}

void GameContextDrawerView::Update()
{
    _titleLabel->SetPosition(_position.x + TITLE_X, TITLE_Y);
    _metaLabel->SetPosition(_position.x + META_X, META_Y);
    _fileNameLabel->SetPosition(_position.x + FILENAME_X, FILENAME_Y);

    for (int i = 0; i < _actionCount; i++)
    {
        _actionRows[i]->SetPosition(_position.x + ACTIONS_X, ACTIONS_START_Y + i * ACTIONS_PITCH_Y);
    }

    if (_icon)
    {
        _icon->SetPosition(_position.x + HEADER_ICON_X, HEADER_ICON_Y);
        _icon->Update();
    }

    DialogView::Update();
}

void GameContextDrawerView::Draw(GraphicsContext& graphicsContext)
{
    graphicsContext.SetClipArea(GetBounds());
    u32 oldPrio = graphicsContext.SetPriority(1);
    {
        auto backColor = _materialColorScheme->GetColor(md::sys::color::surfaceContainerLow);
        _titleLabel->SetBackgroundColor(backColor);
        _titleLabel->SetForegroundColor(_materialColorScheme->onSurface);
        _metaLabel->SetBackgroundColor(backColor);
        _metaLabel->SetForegroundColor(_materialColorScheme->primary);
        _fileNameLabel->SetBackgroundColor(backColor);
        _fileNameLabel->SetForegroundColor(_materialColorScheme->onSurfaceVariant);

        DialogView::Draw(graphicsContext);

        if (_icon && graphicsContext.IsVisible(Rectangle(_position.x + HEADER_ICON_X, HEADER_ICON_Y, 32, 32)))
        {
            _icon->Draw(graphicsContext, backColor);
        }
    }
    graphicsContext.SetPriority(oldPrio);
    graphicsContext.ResetClipArea();
}

void GameContextDrawerView::VBlank()
{
    DialogView::VBlank();
}

void GameContextDrawerView::Focus(FocusManager& focusManager)
{
    if (_actionCount > 0)
        focusManager.Focus(_actionRows[0]);
    else
        focusManager.Focus(SharedFromThis());
}

SharedPtr<View> GameContextDrawerView::MoveFocus(
    const SharedPtr<View>& currentFocus, FocusMoveDirection direction, View* source)
{
    for (int i = 0; i < _actionCount; i++)
    {
        if (currentFocus.GetPointer() == _actionRows[i].GetPointer())
        {
            if (direction == FocusMoveDirection::Up && i > 0)
                return _actionRows[i - 1];
            if (direction == FocusMoveDirection::Down && i + 1 < _actionCount)
                return _actionRows[i + 1];
            return nullptr;
        }
    }
    return nullptr;
}

bool GameContextDrawerView::HandleInput(const InputProvider& inputProvider, FocusManager& focusManager)
{
    if (inputProvider.Triggered(InputKey::B | InputKey::Y | InputKey::DpadRight))
    {
        Close();
        return true;
    }
    return false;
}

void GameContextDrawerView::HandlePenDown(const Point& touchPoint, FocusManager& focusManager)
{
    DialogView::HandlePenDown(touchPoint, focusManager);
    if (!GetBounds().Contains(touchPoint))
    {
        _oobPenDown = true;
    }
}

void GameContextDrawerView::HandlePenMove(const Point& touchPoint, FocusManager& focusManager)
{
    DialogView::HandlePenMove(touchPoint, focusManager);
    if (GetBounds().Contains(touchPoint))
    {
        _oobPenDown = false;
    }
}

void GameContextDrawerView::HandlePenUp(const Point& lastTouchPoint, FocusManager& focusManager)
{
    DialogView::HandlePenUp(lastTouchPoint, focusManager);
    if (_oobPenDown && !GetBounds().Contains(lastTouchPoint))
    {
        Close();
    }
    _oobPenDown = false;
}

void GameContextDrawerView::Close()
{
    _romBrowserController->HideGameInfo();
}
