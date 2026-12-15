#include "common.h"
#include <algorithm>
#include <nds/arm9/cache.h>
#include "core/mini-printf.h"
#include "fat/Directory.h"
#include "fat/File.h"
#include "ThemeInfoManager.h"

ThemeInfoManager::ThemeInfoManager(const ThemeRepository& themeRepository)
    : _themeRepository(themeRepository)
    , _extraThemeInfo(std::make_unique<AtomicSharedPtr<ExtraThemeInfo>[]>(themeRepository.GetThemeCount())) { }

void ThemeInfoManager::LoadThemeInfo(int index)
{
    auto extraThemeInfo = SharedPtr<ExtraThemeInfo>::MakeShared();
    extraThemeInfo->themeInfo = _themeRepository.LoadThemeInfo(index);
    if (extraThemeInfo->themeInfo)
    {
        LoadThemeIcon(extraThemeInfo);
        LoadThemePreviewImage(extraThemeInfo);
        _extraThemeInfo[index] = std::move(extraThemeInfo);
    }
}

void ThemeInfoManager::ReleaseThemeInfo(int index)
{
    _extraThemeInfo[index].Reset();
}

void ThemeInfoManager::LoadThemeIcon(SharedPtr<ExtraThemeInfo>& extraThemeInfo)
{
    char pathBuffer[256];
    mini_snprintf(pathBuffer, sizeof(pathBuffer), "/_pico/themes/%s", extraThemeInfo->themeInfo->GetFolderName());
    auto folderDir = std::make_unique<Directory>();
    if (folderDir->Open(pathBuffer) == FR_OK)
    {
        FILINFO folderFileInfo;
        while (folderDir->Read(&folderFileInfo) == FR_OK && folderFileInfo.fname[0] != 0)
        {
            if (!(folderFileInfo.fattrib & AM_DIR) && !strcasecmp(folderFileInfo.fname, "icon.bmp"))
            {
                extraThemeInfo->iconData = SharedPtr<BmpFileIconData>::MakeShared(
                    FastFileRef(folderDir->GetFatFsDirectory(), &folderFileInfo));
                break;
            }
        }
    }
}

void ThemeInfoManager::LoadThemePreviewImage(SharedPtr<ExtraThemeInfo>& extraThemeInfo)
{
    bool previewOk = false;
    char pathBuffer[256];
    mini_snprintf(pathBuffer, sizeof(pathBuffer), "/_pico/themes/%s/preview.bin", extraThemeInfo->themeInfo->GetFolderName());
    auto file = std::make_unique<File>();
    if (file->Open(pathBuffer, FA_READ) == FR_OK &&
        file->ReadExact(extraThemeInfo->previewImage, 256 * 192 * 2))
    {
        previewOk = true;
    }
    file->Close();

    if (!previewOk)
    {
        if (extraThemeInfo->themeInfo->GetType() == ThemeType::Custom)
        {
            mini_snprintf(pathBuffer, sizeof(pathBuffer), "/_pico/themes/%s/topbg.bin", extraThemeInfo->themeInfo->GetFolderName());
            if (file->Open(pathBuffer, FA_READ) == FR_OK &&
                file->ReadExact(extraThemeInfo->previewImage, 256 * 192 * 2))
            {
                previewOk = true;
            }
        }
    }

    if (!previewOk)
    {
        // Synthesize a live 16-bit Aura preview card from the theme's accent & dark/light polarity
        const auto& pc = extraThemeInfo->themeInfo->GetPrimaryColor();
        bool dark = extraThemeInfo->themeInfo->GetIsDarkTheme();
        int bgR0 = dark ? 16 : 252, bgG0 = dark ? 12 : 246, bgB0 = dark ? 26 : 250;
        int bgR1 = dark ? 30 : 238, bgG1 = dark ? 22 : 228, bgB1 = dark ? 44 : 242;
        u16* dst = extraThemeInfo->previewImage;
        for (int y = 0; y < 192; ++y)
        {
            int rBase = bgR0 + ((bgR1 - bgR0) * y) / 191;
            int gBase = bgG0 + ((bgG1 - bgG0) * y) / 191;
            int bBase = bgB0 + ((bgB1 - bgB0) * y) / 191;
            int dy = y - 84;
            for (int x = 0; x < 256; ++x)
            {
                int dx = x - 128;
                int d2 = dx * dx + dy * dy;
                int rr = rBase, gg = gBase, bb = bBase;
                if (d2 < 82 * 82)
                {
                    int t = ((82 * 82 - d2) * 110) / (82 * 82);
                    rr = (rr * (255 - t) + pc.r * t) >> 8;
                    gg = (gg * (255 - t) + pc.g * t) >> 8;
                    bb = (bb * (255 - t) + pc.b * t) >> 8;
                }
                // Mini Aura UI mockup window card in center (x=54..202, y=42..142)
                if (x >= 54 && x < 202 && y >= 42 && y < 142)
                {
                    bool border = (x == 54 || x == 201 || y == 42 || y == 141);
                    if (border)
                    {
                        rr = (rr + pc.r) >> 1;
                        gg = (gg + pc.g) >> 1;
                        bb = (bb + pc.b) >> 1;
                    }
                    else if (y >= 46 && y < 56 && x >= 60 && x < 196)
                    {
                        // Mini top status / accent strip
                        rr = pc.r; gg = pc.g; bb = pc.b;
                    }
                    else if (y >= 64 && y < 114 && x >= 64 && x < 192)
                    {
                        // 2x3 miniature game icon grid tiles
                        int gx = x - 64;
                        int gy = y - 64;
                        int col = gx / 44;
                        int row = gy / 26;
                        int lx = gx % 44;
                        int ly = gy % 26;
                        if (col < 3 && row < 2 && lx < 38 && ly < 22)
                        {
                            bool focused = (col == 1 && row == 0);
                            if (focused && (lx == 0 || lx == 37 || ly == 0 || ly == 21))
                            {
                                rr = pc.r; gg = pc.g; bb = pc.b;
                            }
                            else
                            {
                                int shift = (col + row * 2) * 18;
                                rr = std::clamp((pc.r * 2 + (dark ? 60 : 180) + shift) / 3, 0, 255);
                                gg = std::clamp((pc.g * 2 + (dark ? 50 : 180) + (col * 28)) / 3, 0, 255);
                                bb = std::clamp((pc.b * 2 + (dark ? 80 : 190) + (row * 30)) / 3, 0, 255);
                            }
                        }
                        else
                        {
                            rr = dark ? 26 : 250;
                            gg = dark ? 20 : 244;
                            bb = dark ? 38 : 248;
                        }
                    }
                    else if (y >= 122 && y < 134 && x >= 64 && x < 192)
                    {
                        // Mini bottom dock (left accent Play pill + right Options pill)
                        if (x < 136)
                        {
                            rr = pc.r; gg = pc.g; bb = pc.b;
                        }
                        else if (x >= 142)
                        {
                            rr = dark ? 48 : 234;
                            gg = dark ? 38 : 220;
                            bb = dark ? 64 : 230;
                        }
                        else
                        {
                            rr = dark ? 26 : 250;
                            gg = dark ? 20 : 244;
                            bb = dark ? 38 : 248;
                        }
                    }
                    else
                    {
                        rr = dark ? 26 : 250;
                        gg = dark ? 20 : 244;
                        bb = dark ? 38 : 248;
                    }
                }
                dst[y * 256 + x] = static_cast<u16>(0x8000u | (std::clamp(rr, 0, 255) >> 3) |
                    ((std::clamp(gg, 0, 255) >> 3) << 5) | ((std::clamp(bb, 0, 255) >> 3) << 10));
            }
        }
    }

    DC_FlushRange(extraThemeInfo->previewImage, 256 * 192 * 2);
}
