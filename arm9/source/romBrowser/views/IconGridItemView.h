#pragma once
#include <memory>
#include "romBrowser/viewModels/IRomBrowserItemViewModel.h"
#include "gui/views/View.h"
#include "../FileType/FileIcon.h"
#include "RomBrowserItemInputHandler.h"

class MaterialColorScheme;

class IconGridItemView : public View
{
public:
    class VramToken
    {
        u32 _vramOffset;
        u32 _auxVramOffset;
    public:
        VramToken()
            : _vramOffset(0), _auxVramOffset(0) { }

        explicit VramToken(u32 offset, u32 auxOffset = 0)
            : _vramOffset(offset), _auxVramOffset(auxOffset) { }

        constexpr u32 GetVramOffset() const { return _vramOffset; }
        constexpr u32 GetAuxVramOffset() const { return _auxVramOffset; }
    };

    void InitVram(const VramContext& vramContext) override;
    void Update() override;

    bool HandleInput(const InputProvider& inputProvider, FocusManager& focusManager) override;
    void HandlePenDown(const Point& touchPoint, FocusManager& focusManager) override;
    void HandlePenMove(const Point& touchPoint, FocusManager& focusManager) override;
    void HandlePenUp(const Point& lastTouchPoint, FocusManager& focusManager) override;

    void SetIcon(std::unique_ptr<FileIcon> icon)
    {
        _icon = std::move(icon);
        if (_icon)
        {
            _icon->SetVramAddress(_iconVram, _iconVramOffset);
        }
    }

    void UploadIconGraphics() const
    {
        if (_icon)
        {
            _icon->UploadGraphics();
        }
    }

    void SetFavorite(bool favorite) { _isFavorite = favorite; }
    bool IsFavorite() const { return _isFavorite; }

    virtual void SetGraphics(const VramToken& vramToken) { }

    IRomBrowserItemViewModel& GetViewModel() const
    {
        return *_viewModel;
    }

protected:
    std::unique_ptr<IRomBrowserItemViewModel> _viewModel;
    std::unique_ptr<FileIcon> _icon;
    vu16* _iconVram;
    u32 _iconVramOffset;
    bool _isFavorite = false;
    RomBrowserItemInputHandler _inputHandler;

    explicit IconGridItemView(std::unique_ptr<IRomBrowserItemViewModel> viewModel)
        : _viewModel(std::move(viewModel)), _inputHandler(this, _viewModel.get()) { }
};
