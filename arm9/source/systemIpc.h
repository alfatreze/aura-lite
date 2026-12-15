#pragma once
#include <nds/ndstypes.h>

void sys_ipcInit();

/// @brief Reads battery status from ARM7 PMIC/MCU.
/// @return Bits 0..2 = battery level (0..4), bit 7 = charger connected (0x80).
u8 sys_getBatteryStatus();

/// @brief Reads current screen backlight level (0..3 on DS Lite, 0..4 on DSi).
u8 sys_getBacklightLevel(u8* outMaxLevel = nullptr);

/// @brief Cycles screen backlight brightness on ARM7 PMIC/MCU and returns new level.
u8 sys_cycleBacklightLevel(u8* outMaxLevel = nullptr);

/// @brief Returns true on DS / DS Lite when a valid Slot-2 GBA cartridge is inserted.
bool sys_hasSlot2Gba();

/// @brief Switches hardware cleanly into Slot-2 GBA mode (does not return).
[[noreturn]] void sys_bootSlot2Gba();
