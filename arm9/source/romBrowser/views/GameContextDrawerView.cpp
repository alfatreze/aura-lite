#include "common.h"
#include "gui/RoundedPillTiles.h"
#include <algorithm>
#include <string.h>
#include <nds/arm9/cache.h>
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
#include "bgm/UiSoundService.h"
#include "smallHeartIcon.h"
#include "smallHeartIconFilled.h"
#include "GameContextDrawerView.h"

namespace
{
    constexpr int HEADER_ICON_X = 10;
    constexpr int HEADER_ICON_Y = 6;
    constexpr int TITLE_X = 48;
    constexpr int TITLE_Y = 2;
    constexpr int META_X = 48;
    constexpr int META_Y = 18;
    constexpr int FILENAME_X = 10;
    constexpr int FILENAME_Y = 34;
    constexpr int ACTIONS_X = 8;
    constexpr int ACTIONS_START_Y = 46;
    constexpr int ACTIONS_PITCH_Y = 18;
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
    _label->SetPosition(_position.x + (_iconVramOffset != 0xFFFFFFFF ? 26 : 10), _position.y);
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
        backColor = RgbMixer::Lerp(backColor, _materialColorScheme->primary, 22, 100);

        u32 selectorPalRow = graphicsContext.GetPaletteManager().AllocRow(
            GradientPalette(backColor, backColor), _position.y, _position.y + 16);
        RoundedPillTiles::DrawPill32x16(graphicsContext,
            _position.x, _position.y, 152,
            _selectorCapVramOffset, _selectorMidVramOffset, selectorPalRow);
    }

    _label->SetBackgroundColor(backColor);
    if (_accentText)
        _label->SetForegroundColor(_materialColorScheme->primary);
    else
        _label->SetForegroundColor(highlighted ? _materialColorScheme->onSurface : _materialColorScheme->onSurfaceVariant);
    _label->Draw(graphicsContext);

    if (_iconVramOffset != 0xFFFFFFFF)
    {
        u32 iconPalRow = graphicsContext.GetPaletteManager().AllocRow(
            GradientPalette(backColor, _materialColorScheme->primary),
            _position.y, _position.y + 16);
        auto iconOam = graphicsContext.GetOamManager().AllocOams(1);
        OamBuilder::OamWithSize<16, 16>(_position.x + 6, _position.y, _iconVramOffset >> 7)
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
    if (inputProvider.Triggered(InputKey::X) && _altAction)
    {
        _altAction(_altActionArg);
        return true;
    }
    return View::HandleInput(inputProvider, focusManager);
}

void GameContextDrawerView::ActionRowView::HandlePenDown(const Point& touchPoint, FocusManager& focusManager)
{
    (void)focusManager;
    if (GetBounds().Contains(touchPoint))
        _penDown = true;
}

void GameContextDrawerView::ActionRowView::HandlePenMove(const Point& touchPoint, FocusManager& focusManager)
{
    (void)focusManager;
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

    bool isFolder = _fileInfo.GetFileType()->GetClassification() == FileTypeClassification::Folder;
    bool isNds = _fileInfo.GetFileType() == &NdsFileType::sInstance;
    bool isWrapped = _romBrowserController->IsGameGiftWrapped(_fileInfo);
    bool kiosk = _romBrowserController->GetAppSettings().kioskMode;

    if (isWrapped)
    {
        _titleLabel->SetText("Mystery Gift");
        _fileNameLabel->SetText("Wrapped Title");
        _metaLabel->SetText("Tap Unwrap to reveal!");
        _icon = _fileInfo.GetFileType()->CreateFileIcon(_fileInfo.GetFileName(), _themeFileIconFactory);
    }
    else
    {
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
                mini_snprintf(metaBuf, sizeof(metaBuf), "%.4s - %s", gameCode, sizeBuf);
            else
                mini_snprintf(metaBuf, sizeof(metaBuf), "%s - %s", _fileInfo.GetFileType()->GetShortName(), sizeBuf);
        }
        _metaLabel->SetText(metaBuf);

        _icon = internalInfo ? internalInfo->CreateGameIcon() : nullptr;
        if (!_icon)
        {
            _icon = _fileInfo.GetFileType()->CreateFileIcon(_fileInfo.GetFileName(), _themeFileIconFactory);
        }
    }

    // 0. Launch / Open Folder / Unwrap Gift
    {
        auto row = ActionRowView::CreateShared(_materialColorScheme, fontRepository);
        row->SetText(isFolder ? "Open Folder" : (isWrapped ? "Unwrap Gift" : "Launch"));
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

    // 1. Multi-slot Save Selector (NDS only)
    if (isNds && !kiosk)
    {
        auto row = ActionRowView::CreateShared(_materialColorScheme, fontRepository);
        _saveSlotRowIdx = _actionCount;
        row->SetAction([] (void* arg)
        {
            auto* self = static_cast<GameContextDrawerView*>(arg);
            self->_romBrowserController->CycleGameSaveSlot(self->_fileInfo);
            self->UpdateSaveSlotRow();
        }, this);
        AddChildTail(row.GetPointer());
        _actionRows[_actionCount++] = std::move(row);
    }

    // 2. Backup Save (.sav) (NDS only)
    if (isNds && !kiosk)
    {
        auto row = ActionRowView::CreateShared(_materialColorScheme, fontRepository);
        _backupRowIdx = _actionCount;
        row->SetText("Backup Save (.sav)");
        row->SetAction([] (void* arg)
        {
            auto* self = static_cast<GameContextDrawerView*>(arg);
            char status[32];
            self->_romBrowserController->BackupGameSave(self->_fileInfo, status, sizeof(status));
            self->_actionRows[self->_backupRowIdx]->SetText(status);
        }, this);
        AddChildTail(row.GetPointer());
        _actionRows[_actionCount++] = std::move(row);
    }

    // 3. Cheats (NDS only: A/Tap opens cheats list, X toggles game cheats on/off)
    if (isNds && !kiosk)
    {
        auto row = ActionRowView::CreateShared(_materialColorScheme, fontRepository);
        _cheatsRowIdx = _actionCount;
        row->SetAction([] (void* arg)
        {
            auto* self = static_cast<GameContextDrawerView*>(arg);
            self->_romBrowserController->ShowCheats(self->_fileInfo);
        }, this);
        row->SetAltAction([] (void* arg)
        {
            auto* self = static_cast<GameContextDrawerView*>(arg);
            self->_romBrowserController->ToggleGameCheats(self->_fileInfo);
            self->UpdateCheatsRow();
        }, this);
        AddChildTail(row.GetPointer());
        _actionRows[_actionCount++] = std::move(row);
    }

    // 4. Favorite toggle (files)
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

    // 5. Read Manual (if present) or Game Notes
    if (_actionCount < MAX_ACTIONS)
    {
        bool hasManual = _romBrowserController->HasGameManual(_fileInfo);
        auto row = ActionRowView::CreateShared(_materialColorScheme, fontRepository);
        row->SetText(hasManual ? "Read Manual" : "Game Notes");
        row->SetAction(hasManual
            ? static_cast<ActionRowView::action_t>([] (void* arg)
            {
                auto* self = static_cast<GameContextDrawerView*>(arg);
                self->_romBrowserController->OpenGameManual(self->_fileInfo);
            })
            : static_cast<ActionRowView::action_t>([] (void* arg)
            {
                auto* self = static_cast<GameContextDrawerView*>(arg);
                self->_romBrowserController->OpenGameNotes(&self->_fileInfo);
            }), this);
        AddChildTail(row.GetPointer());
        _actionRows[_actionCount++] = std::move(row);
    }

    // 6. 3DS Wrap/Unwrap Gift (non-folder files, non-kiosk)
    if (!isFolder && !kiosk && _actionCount < MAX_ACTIONS)
    {
        auto row = ActionRowView::CreateShared(_materialColorScheme, fontRepository);
        _giftWrapRowIdx = _actionCount;
        row->SetText(_romBrowserController->IsGameGiftWrapped(_fileInfo) ? "Unwrap Gift" : "Wrap as Gift");
        row->SetAction([] (void* arg)
        {
            auto* self = static_cast<GameContextDrawerView*>(arg);
            self->_romBrowserController->ToggleGameGiftWrap(self->_fileInfo);
            self->_actionRows[self->_giftWrapRowIdx]->SetText(
                self->_romBrowserController->IsGameGiftWrapped(self->_fileInfo) ? "Unwrap Gift" : "Wrap as Gift");
        }, this);
        AddChildTail(row.GetPointer());
        _actionRows[_actionCount++] = std::move(row);
    }

    // Display & Themes (for folders / non-NDS)
    if (!isNds && !kiosk && _actionCount < MAX_ACTIONS)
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

    // 7. Hide from List (with X-alt Safe 2-Tap Delete when single remaining slot, or separate rows if room)
    if (!kiosk && _actionCount < MAX_ACTIONS)
    if (!isFolder && !kiosk && _actionCount < MAX_ACTIONS)
    {
        bool canDelete = !isFolder && !_fileInfo.IsReadOnly();
        bool combineHideAndDelete = canDelete && (_actionCount == MAX_ACTIONS - 1);
        auto row = ActionRowView::CreateShared(_materialColorScheme, fontRepository);
        if (combineHideAndDelete)
        {
            _deleteRowIdx = _actionCount;
            row->SetText("Hide (X: Delete)");
            row->SetAction([] (void* arg)
            {
                auto* self = static_cast<GameContextDrawerView*>(arg);
                self->_romBrowserController->HideFile(self->_fileInfo);
                self->Close();
            }, this);
            row->SetAltAction([] (void* arg)
            {
                auto* self = static_cast<GameContextDrawerView*>(arg);
                if (!self->_deleteArmed)
                {
                    self->_deleteArmed = true;
                    self->_actionRows[self->_deleteRowIdx]->SetText("Press X to Delete");
                    self->_actionRows[self->_deleteRowIdx]->SetAccentText(true);
                    gUiSoundService.Play(UiSound::ScrollTick);
                }
                else if (self->_romBrowserController->DeleteFile(self->_fileInfo))
                {
                    self->Close();
                }
            }, this);
        }
        else
        {
            row->SetText("Hide from List");
            row->SetAction([] (void* arg)
            {
                auto* self = static_cast<GameContextDrawerView*>(arg);
                self->_romBrowserController->HideFile(self->_fileInfo);
                self->Close();
            }, this);
        }
        AddChildTail(row.GetPointer());
        _actionRows[_actionCount++] = std::move(row);
    }

    // Optional Unhide All row if user has hidden items and slot remains
    if (!kiosk && _romBrowserController->GetHiddenCount() > 0 && _actionCount < MAX_ACTIONS)
    {
        auto row = ActionRowView::CreateShared(_materialColorScheme, fontRepository);
        row->SetText("Unhide All Files");
        row->SetAction([] (void* arg)
        {
            auto* self = static_cast<GameContextDrawerView*>(arg);
            self->_romBrowserController->UnhideAll();
            self->Close();
        }, this);
        AddChildTail(row.GetPointer());
        _actionRows[_actionCount++] = std::move(row);
    }

    // 8. Standalone Safe 2-Tap Delete (when space remains)
    if (!isFolder && !kiosk && !_fileInfo.IsReadOnly() && _deleteRowIdx < 0 && _actionCount < MAX_ACTIONS)
    {
        auto row = ActionRowView::CreateShared(_materialColorScheme, fontRepository);
        _deleteRowIdx = _actionCount;
        row->SetText("Delete File");
        row->SetAction([] (void* arg)
        {
            auto* self = static_cast<GameContextDrawerView*>(arg);
            if (!self->_deleteArmed)
            {
                self->_deleteArmed = true;
                self->_actionRows[self->_deleteRowIdx]->SetText("Tap Again to Delete");
                self->_actionRows[self->_deleteRowIdx]->SetAccentText(true);
                gUiSoundService.Play(UiSound::ScrollTick);
            }
            else if (self->_romBrowserController->DeleteFile(self->_fileInfo))
            {
                self->Close();
            }
        }, this);
        AddChildTail(row.GetPointer());
        _actionRows[_actionCount++] = std::move(row);
    }

    UpdateSaveSlotRow();
    UpdateCheatsRow();
    UpdateFavoriteRowState();
    gUiSoundService.Play(UiSound::DrawerSlide);
}

void GameContextDrawerView::UpdateSaveSlotRow()
{
    if (_saveSlotRowIdx < 0)
        return;

    u8 slot = _romBrowserController->GetGameSaveSlot(_fileInfo);
    if (slot == 0)
        _actionRows[_saveSlotRowIdx]->SetText("Save Slot: Default");
    else
    {
        char buf[24];
        mini_snprintf(buf, sizeof(buf), "Save Slot: Slot %u", slot);
        _actionRows[_saveSlotRowIdx]->SetText(buf);
    }
}

void GameContextDrawerView::UpdateCheatsRow()
{
    if (_cheatsRowIdx < 0)
        return;

    bool enabled = _romBrowserController->GetGameCheatsEnabled(_fileInfo);
    _actionRows[_cheatsRowIdx]->SetText(enabled ? "Cheats: On (X)" : "Cheats: Off (X)");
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

        constexpr u32 PILL_BYTES = RoundedPillTiles::TILE32x16_BYTES;
        u32 capOffset = objVramManager->Alloc(PILL_BYTES * 2);
        u32 midOffset = capOffset + PILL_BYTES;
        alignas(32) u32 pillCap[PILL_BYTES / 4];
        alignas(32) u32 pillMid[PILL_BYTES / 4];
        alignas(32) u32 unusedKey[PILL_BYTES / 4];
        RoundedPillTiles::BuildSmallPill16(pillCap, pillMid, unusedKey);
        dma_ntrCopy32(3, pillCap, objVramManager->GetVramAddress(capOffset), PILL_BYTES);
        dma_ntrCopy32(3, pillMid, objVramManager->GetVramAddress(midOffset), PILL_BYTES);

        _heartOutlineVramOffset = LoadTiles(*objVramManager, smallHeartIconTiles, smallHeartIconTilesLen);
        _heartFilledVramOffset = LoadTiles(*objVramManager, smallHeartIconFilledTiles, smallHeartIconFilledTilesLen);

        for (int i = 0; i < _actionCount; i++)
        {
            _actionRows[i]->SetSelectorVramOffset(capOffset, midOffset);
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
    (void)source;
    for (int i = 0; i < _actionCount; i++)
    {
        if (currentFocus.GetPointer() == _actionRows[i].GetPointer())
        {
            if (direction == FocusMoveDirection::Up && i > 0)
            {
                gUiSoundService.Play(UiSound::ScrollTick);
                return _actionRows[i - 1];
            }
            if (direction == FocusMoveDirection::Down && i + 1 < _actionCount)
            {
                gUiSoundService.Play(UiSound::ScrollTick);
                return _actionRows[i + 1];
            }
            return nullptr;
        }
    }
    return nullptr;
}

bool GameContextDrawerView::HandleInput(const InputProvider& inputProvider, FocusManager& focusManager)
{
    (void)focusManager;
    if (inputProvider.Triggered(InputKey::B | InputKey::Y | InputKey::DpadRight))
    {
        gUiSoundService.Play(UiSound::Cancel);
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
        gUiSoundService.Play(UiSound::Cancel);
        Close();
    }
    _oobPenDown = false;
}

void GameContextDrawerView::Close()
{
    _romBrowserController->HideGameInfo();
}
