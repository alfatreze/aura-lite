#pragma once

class GraphicsContext;
class VramContext;
class IVramManager;
class ITheme;

class IThemeBackground
{
public:
    virtual ~IThemeBackground() = 0;

    /// @brief Updates the background.
    virtual void Update() { }

    /// @brief Draws the background.
    /// @param graphicsContext The graphics context to use.
    virtual void Draw(GraphicsContext& graphicsContext) { }

    /// @brief Performs vblank processes for the background.
    virtual void VBlank() { }

    /// @brief Loads the resources for this background.
    /// @param theme The theme the background belongs to.
    /// @param vramContext The vram context.
    virtual void LoadResources(const ITheme& theme, const VramContext& vramContext) { }

    /// @brief Optional runtime petal density update (0 = Off .. 3 = Abundant).
    virtual void SetPetalDensity(u8 density) { (void)density; }

    /// @brief Selects the DS-compatible top-screen Backdrop FX mode (0=Sakura, 1=Silk, 2=Bokeh, 3=Calm).
    virtual void SetBackdropFxMode(u8 mode) { (void)mode; }

    /// @brief Applies a gentle interactive breeze impulse to ambient background particles.
    virtual void AddWindImpulse(s16 deltaPx) { (void)deltaPx; }

    /// @brief Triggers a celebratory 3D burst particle fountain at the given screen coordinates.
    virtual void TriggerUnwrapBurst(int originX, int originY) { (void)originX; (void)originY; }
};

inline IThemeBackground::~IThemeBackground() { }
