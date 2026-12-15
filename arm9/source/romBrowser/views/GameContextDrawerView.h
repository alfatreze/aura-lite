#pragma once
#include <array>
#include <memory>
#include "gui/views/DialogView.h"
#include "gui/views/Label2DView.h"
#include "romBrowser/FileInfo.h"
#include "romBrowser/FileType/FileIcon.h"

class IRomBrowserController;
class IThemeFileIconFactory;
class MaterialColorScheme;
class IFontRepository;
class IVramManager;

class GameContextDrawerView : public DialogView
{
    SHARED_ONLY(GameContextDrawerView)

public:
    class ActionRowView : public View
    {
        SHARED_ONLY(ActionRowView)

    public:
        typedef void (*action_t)(void* arg);

        void InitVram(const VramContext& vramContext) override;
        void Update() override;
        void Draw(GraphicsContext& graphicsContext) override;
        void VBlank() override;

        bool HandleInput(const InputProvider& inputProvider, FocusManager& focusManager) override;
        void HandlePenDown(const Point& touchPoint, FocusManager& focusManager) override;
        void HandlePenMove(const Point& touchPoint, FocusManager& focusManager) override;
        void HandlePenUp(const Point& lastTouchPoint, FocusManager& focusManager) override;

        Rectangle GetBounds() const override
        {
            return Rectangle(_position, 152, 16);
        }

        void SetText(const char* text) { _label->SetText(text); }
        void SetText(const char16_t* text) { _label->SetText(text); }
        void SetIconVramOffset(u32 vramOffset) { _iconVramOffset = vramOffset; }
        void SetSelectorVramOffset(u32 capVramOffset, u32 midVramOffset)
        {
            _selectorCapVramOffset = capVramOffset;
            _selectorMidVramOffset = midVramOffset;
        }
        void SetAccentText(bool accent) { _accentText = accent; }
        void SetAction(action_t action, void* arg)
        {
            _action = action;
            _actionArg = arg;
        }
        void SetAltAction(action_t action, void* arg)
        {
            _altAction = action;
            _altActionArg = arg;
        }

    private:
        SharedPtr<Label2DView> _label;
        const MaterialColorScheme* _materialColorScheme;
        u32 _selectorCapVramOffset = 0;
        u32 _selectorMidVramOffset = 0;
        u32 _iconVramOffset = 0xFFFFFFFF;
        action_t _action = nullptr;
        void* _actionArg = nullptr;
        action_t _altAction = nullptr;
        void* _altActionArg = nullptr;
        bool _penDown = false;
        bool _accentText = false;

        ActionRowView(const MaterialColorScheme* materialColorScheme, const IFontRepository* fontRepository);
    };

    void InitVram(const VramContext& vramContext) override;
    void Update() override;
    void Draw(GraphicsContext& graphicsContext) override;
    void VBlank() override;

    void Focus(FocusManager& focusManager) override;
    SharedPtr<View> MoveFocus(const SharedPtr<View>& currentFocus, FocusMoveDirection direction, View* source) override;
    bool HandleInput(const InputProvider& inputProvider, FocusManager& focusManager) override;
    void HandlePenDown(const Point& touchPoint, FocusManager& focusManager) override;
    void HandlePenMove(const Point& touchPoint, FocusManager& focusManager) override;
    void HandlePenUp(const Point& lastTouchPoint, FocusManager& focusManager) override;

    Rectangle GetBounds() const override
    {
        return Rectangle(_position.x, 0, 256 - _position.x, 192);
    }

    Rectangle GetFullyCoveredArea() const override
    {
        return Rectangle(_position.x + 8, 0, std::max(0, 256 - (_position.x + 8)), 192);
    }

    constexpr DialogType GetDialogType() const override { return DialogType::SideDrawer; }
    void RequestClose() override { Close(); }

private:
    static constexpr int MAX_ACTIONS = 8;

    FileInfo _fileInfo;
    IRomBrowserController* _romBrowserController;
    const IThemeFileIconFactory* _themeFileIconFactory;
    const MaterialColorScheme* _materialColorScheme;
    std::unique_ptr<FileIcon> _icon;
    SharedPtr<Label2DView> _titleLabel;
    SharedPtr<Label2DView> _metaLabel;
    SharedPtr<Label2DView> _fileNameLabel;
    std::array<SharedPtr<ActionRowView>, MAX_ACTIONS> _actionRows;
    int _actionCount = 0;
    int _saveSlotRowIdx = -1;
    int _backupRowIdx = -1;
    int _cheatsRowIdx = -1;
    int _favoriteRowIdx = -1;
    int _giftWrapRowIdx = -1;
    int _detailsRowIdx = -1;
    int _deleteRowIdx = -1;
    bool _detailsMode = false;
    bool _deleteArmed = false;
    bool _isFolder = false;
    bool _isNds = false;
    bool _isWrapped = false;
    bool _kiosk = false;
    u32 _heartOutlineVramOffset = 0;
    u32 _heartFilledVramOffset = 0;
    const IFontRepository* _fontRepository = nullptr;
    FocusManager* _focusManager = nullptr;
    bool _oobPenDown = false;

    GameContextDrawerView(
        const FileInfo& fileInfo,
        IRomBrowserController* romBrowserController,
        const IThemeFileIconFactory* themeFileIconFactory,
        const MaterialColorScheme* materialColorScheme,
        const IFontRepository* fontRepository);

    void RebuildActionRows(FocusManager* focusManager);
    void UpdateSaveSlotRow();
    void UpdateCheatsRow();
    void UpdateFavoriteRowState();
    void Close();
    static u32 LoadTiles(IVramManager& vramManager, const unsigned int* tiles, u32 tilesLen);
};
