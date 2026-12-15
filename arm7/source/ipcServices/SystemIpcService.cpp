#include "common.h"
#include <nds/system.h>
#include <libtwl/i2c/i2cMcu.h>
#include <libtwl/spi/spiPmic.h>
#include "systemIpcCommand.h"
#include "SystemIpcService.h"

void SystemIpcService::HandleMessage(u32 data)
{
    u32 result = 0;
    switch (data)
    {
        case SYS_IPC_CMD_GET_BATTERY:
        {
            if (isDSiMode())
            {
                u8 batt = mcu_readReg(MCU_REG_BATT_INFO);
                u8 raw = batt & 0x0F;
                u8 level = (raw == 0) ? 0
                    : (raw <= 3 ? 1
                    : (raw <= 7 ? 2
                    : (raw <= 11 ? 3 : 4)));
                u8 charging = (batt & 0x80) ? 0x80 : 0;
                result = charging | level;
            }
            else
            {
                u8 level = pmic_isBatteryLow() ? 1 : 4;
                u8 charging = pmic_isExternalPowerConnected() ? 0x80 : 0;
                result = charging | level;
            }
            break;
        }
        case SYS_IPC_CMD_GET_BACKLIGHT:
        {
            if (isDSiMode())
            {
                u8 level = mcu_readReg(MCU_REG_BACKLIGHT) & 0x07;
                if (level > 4)
                    level = 4;
                result = 0x10u | level;
            }
            else
            {
                u8 level = pmic_readRegister(PMIC_REG_BACKLIGHT) & PMIC_BACKLIGHT_MASK;
                result = level;
            }
            break;
        }
        case SYS_IPC_CMD_CYCLE_BACKLIGHT:
        {
            if (isDSiMode())
            {
                u8 cur = mcu_readReg(MCU_REG_BACKLIGHT) & 0x07;
                u8 next = (cur + 1) % 5;
                mcu_writeReg(MCU_REG_BACKLIGHT, next);
                result = 0x10u | next;
            }
            else
            {
                u8 reg = pmic_readRegister(PMIC_REG_BACKLIGHT);
                u8 next = ((reg & PMIC_BACKLIGHT_MASK) + 1) & PMIC_BACKLIGHT_MASK;
                pmic_writeRegister(PMIC_REG_BACKLIGHT, (reg & ~PMIC_BACKLIGHT_MASK) | next);
                result = next;
            }
            break;
        }
        case SYS_IPC_CMD_BOOT_SLOT2_GBA:
        {
            _bootSlot2Gba = true;
            result = 1;
            break;
        }
        default:
        {
            break;
        }
    }
    SendResponseMessage(result);
}
