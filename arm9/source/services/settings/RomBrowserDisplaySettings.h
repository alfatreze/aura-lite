#pragma once
#include "RomBrowserLayout.h"
#include "RomBrowserSortMode.h"

class RomBrowserDisplaySettings
{
public:
    RomBrowserLayout layout = RomBrowserLayout::BannerList;
    RomBrowserSortMode sortMode = RomBrowserSortMode::NameAscending;
};
