#pragma once
#include <algorithm>
#include <string.h>
#include <vector>
#include "json/ArduinoJson.h"
#include "core/String.h"
#include "AppSettings.h"

struct DsBackdropFxPack
{
    String<char, 48> id = "sakura-drift";
    String<char, 48> name = "Sakura Drift";
    String<char, 48> dsFallback = "sakura-drift";
    AppSettings::DsBackdropFxMode mode = AppSettings::DsBackdropFxMode::SakuraDrift;
    u16 particleCount = 12;
    u16 ribbonCount = 2;
    u16 ribbonSegments = 16;
    bool supportsDs = true;
};

/// @brief Parses a modular effect.json payload for DS (clamping DS caps and skipping 3DS-only layers).
inline bool ParseDsBackdropEffectJson(const char* jsonText, size_t jsonLen, DsBackdropFxPack& out)
{
    if (!jsonText || jsonLen == 0)
        return false;

    DynamicJsonDocument doc(8192);
    if (deserializeJson(doc, jsonText, jsonLen) != DeserializationError::Ok)
        return false;

    int ver = doc["schemaVersion"] | 0;
    if (ver != 1)
        return false;

    const char* rawId = doc["id"] | "";
    const char* rawName = doc["name"] | "";
    if (!rawId[0] || !rawName[0])
        return false;

    out = DsBackdropFxPack{};
    out.id = rawId;
    out.name = rawName;
    out.dsFallback = doc["dsFallback"] | "sakura-drift";

    bool hasDsTarget = false;
    auto targets = doc["targets"].as<JsonArrayConst>();
    if (targets.isNull())
    {
        hasDsTarget = true;
    }
    else
    {
        for (auto t : targets)
        {
            const char* ts = t.as<const char*>();
            if (ts && strcasecmp(ts, "ds") == 0)
                hasDsTarget = true;
        }
    }

    bool hasParticles = false;
    bool hasRibbons = false;
    bool hasBokeh = false;
    bool hasGradientOnly = true;

    auto layers = doc["layers"].as<JsonArrayConst>();
    if (layers.isNull() || layers.size() == 0)
        return false;

    size_t idx = 0;
    for (auto layer : layers)
    {
        if (idx >= 4)
            break;
        ++idx;

        const char* kind = layer["kind"] | "";
        if (strcasecmp(kind, "case_refraction") == 0 || strcasecmp(kind, "mesh_grid") == 0)
        {
            // 3DS-only layers are skipped cleanly on DS.
            continue;
        }
        if (strcasecmp(kind, "particles") == 0)
        {
            hasGradientOnly = false;
            int cnt = layer["tiers"]["ds"]["count"] | 12;
            out.particleCount = static_cast<u16>(std::clamp(cnt, 0, 16));
            const char* shape = layer["shape"] | "petal";
            if (strcasecmp(shape, "bokeh_orb") == 0 || strcasecmp(shape, "bokeh") == 0)
                hasBokeh = true;
            else
                hasParticles = true;
        }
        else if (strcasecmp(kind, "ribbons") == 0)
        {
            hasGradientOnly = false;
            hasRibbons = true;
            int rc = layer["tiers"]["ds"]["count"] | 2;
            int seg = layer["tiers"]["ds"]["secondary"] | 16;
            out.ribbonCount = static_cast<u16>(std::clamp(rc, 0, 2));
            out.ribbonSegments = static_cast<u16>(std::clamp(seg, 4, 20));
        }
    }

    out.supportsDs = hasDsTarget && (hasParticles || hasRibbons || hasBokeh || hasGradientOnly);
    if (!out.supportsDs)
    {
        out.mode = AppSettings::ResolveDsBackdropFx(out.dsFallback.GetString(), false);
        return true;
    }

    if (hasRibbons)
        out.mode = AppSettings::DsBackdropFxMode::SilkWave;
    else if (hasBokeh)
        out.mode = AppSettings::DsBackdropFxMode::StarlightBokeh;
    else if (hasParticles)
        out.mode = AppSettings::DsBackdropFxMode::SakuraDrift;
    else
        out.mode = AppSettings::DsBackdropFxMode::Calm;

    return true;
}

/// @brief Scans /_pico/effects and /_aura/effects on SD for compatible drop-in packs.
std::vector<DsBackdropFxPack> ScanDsBackdropEffects();

/// @brief Refreshes the runtime Backdrop FX catalog with the 4 built-in DS packs
///        merged with valid drop-in effect.json packs from picoRoot and auraRoot.
void RefreshDsBackdropFxCatalog(
    const char* picoRoot = "/_pico/effects",
    const char* auraRoot = "/_aura/effects");

/// @brief Returns the active runtime Backdrop FX catalog (seeded with built-ins on first access).
const std::vector<DsBackdropFxPack>& GetDsBackdropFxCatalog();

/// @brief Resolves a Backdrop FX ID through the runtime catalog, honoring reduceMotion
///        and safely resolving 3DS-only dsFallback targets in a single hop.
AppSettings::DsBackdropFxMode ResolveDsBackdropFxFromCatalog(
    const char* rawId,
    bool reduceMotion,
    DsBackdropFxPack* outMatched = nullptr);

/// @brief Returns the human-readable display name for a Backdrop FX ID via the runtime catalog.
const char* GetDsBackdropFxDisplayName(const char* rawId, bool reduceMotion);
