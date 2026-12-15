#include "common.h"
#include <algorithm>
#include "material/scheme/scheme.h"
#include "MaterialColorSchemeFactory.h"

using Rgb888 = Rgb<8, 8, 8>;

static material_color_utilities::Argb Rgb888ToMaterialArgb(const Rgb888& color)
{
    return material_color_utilities::ArgbFromRgb(color.r, color.g, color.b);
}

static Rgb888 MaterialArgbToRgb888(material_color_utilities::Argb color)
{
    return Rgb888(
        material_color_utilities::RedFromInt(color),
        material_color_utilities::GreenFromInt(color),
        material_color_utilities::BlueFromInt(color));
}

void MaterialColorSchemeFactory::FromPrimaryColor(const Rgb<8, 8, 8>& primaryColor,
    bool darkTheme, MaterialColorScheme& materialColorScheme)
{
    auto materialPrimaryColor = Rgb888ToMaterialArgb(primaryColor);
    auto corePalette = material_color_utilities::CorePalette::Of(materialPrimaryColor);
    auto scheme = darkTheme
        ? material_color_utilities::MaterialDarkColorSchemeFromPalette(corePalette)
        : material_color_utilities::MaterialLightColorSchemeFromPalette(corePalette);

    materialColorScheme.primary = MaterialArgbToRgb888(scheme.primary);
    materialColorScheme.onPrimary = MaterialArgbToRgb888(scheme.on_primary);
    materialColorScheme.secondaryContainer = MaterialArgbToRgb888(scheme.secondary_container);
    materialColorScheme.onSecondaryContainer = MaterialArgbToRgb888(darkTheme ? corePalette.neutral().get(96.0) : corePalette.neutral().get(12.0));
    materialColorScheme.tertiary = MaterialArgbToRgb888(scheme.tertiary);
    materialColorScheme.onTertiary = MaterialArgbToRgb888(scheme.on_tertiary);
    materialColorScheme.tertiaryContainer = MaterialArgbToRgb888(darkTheme ? corePalette.primary().get(42.0) : corePalette.primary().get(82.0));
    materialColorScheme.onTertiaryContainer = MaterialArgbToRgb888(darkTheme ? corePalette.neutral().get(96.0) : corePalette.neutral().get(14.0));
    materialColorScheme.inverseOnSurface = MaterialArgbToRgb888(darkTheme ? corePalette.neutral().get(9.0) : corePalette.neutral().get(97.0));
    materialColorScheme.onSurface = MaterialArgbToRgb888(darkTheme ? corePalette.neutral().get(95.0) : corePalette.neutral().get(12.0));
    materialColorScheme.onSurfaceVariant = MaterialArgbToRgb888(darkTheme ? corePalette.neutral_variant().get(76.0) : corePalette.neutral_variant().get(36.0));
    materialColorScheme.surfaceBright = MaterialArgbToRgb888(corePalette.neutral().get(darkTheme ? 18.0 : 99.0));
    materialColorScheme.mainIconBg = MaterialArgbToRgb888(corePalette.secondary().get(darkTheme ? 28.0 : 88.0));
    // materialColorScheme.surfaceContainerLow = MaterialArgbToRgb888(corePalette.neutral().get(darkTheme ? 10.0 : 96.0));
    materialColorScheme.surfaceContainerHighest = MaterialArgbToRgb888(corePalette.neutral().get(darkTheme ? 24.0 : 91.0));
    materialColorScheme.scrim = MaterialArgbToRgb888(corePalette.neutral().get(darkTheme ? 74.0 : 28.0));
    materialColorScheme.outline = MaterialArgbToRgb888(scheme.outline);
}