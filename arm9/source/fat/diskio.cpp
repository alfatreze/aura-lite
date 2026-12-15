/*-----------------------------------------------------------------------*/
/* Low level disk I/O module skeleton for FatFs     (C)ChaN, 2016        */
/*-----------------------------------------------------------------------*/
/* If a working storage control module is available, it should be        */
/* attached to the FatFs via a glue function rather than modifying it.   */
/* This is an example of glue functions to attach various exsisting      */
/* storage control modules to the FatFs module with a defined API.       */
/*-----------------------------------------------------------------------*/

#include "common.h"
#include <libtwl/rtos/rtosIrq.h>
#include <libtwl/rtos/rtosEvent.h>
#include <libtwl/rtos/rtosMutex.h>
#include "ff.h"			/* Obtains integer types */
#include "diskio.h"		/* Declarations of disk functions */
#include "dsiSdIpc.h"
#include "dldiIpc.h"
#include "core/semihosting.h"
#include "core/Environment.h"

/* Definitions of physical drive number for each drive */
#define DEV_FAT		0 //dldi
#define DEV_SD		1 //dsi sd
#define DEV_PC		2 //image on pc via semihosting
#define DEV_PC2		3 //image on pc via agb semihosting

static int sPcFileHandle;
static rtos_event_t sSemihostingCommandDoneEvent;
static rtos_mutex_t sSemihostingMutex;

/*-----------------------------------------------------------------------*/
/* Get Drive Status                                                      */
/*-----------------------------------------------------------------------*/

 DSTATUS disk_status (
    BYTE pdrv		/* Physical drive nmuber to identify the drive */
)
{
    return 0;
}

// extern FN_MEDIUM_STARTUP _DLDI_startup_ptr;
// extern FN_MEDIUM_READSECTORS _DLDI_readSectors_ptr;

static void gbaIrq(u32 mask)
{
    rtos_signalEvent(&sSemihostingCommandDoneEvent);
}

/*-----------------------------------------------------------------------*/
/* Inidialize a Drive                                                    */
/*-----------------------------------------------------------------------*/

 DSTATUS disk_initialize (
    BYTE pdrv				/* Physical drive nmuber to identify the drive */
)
{
    if (pdrv == DEV_FAT)
    {
        return 0;
    }
    else if (Environment::IsDsiMode() && pdrv == DEV_SD)
    {
        // sdmmc_sd_startup();
        return 0;
    }
    else if (pdrv == DEV_PC)
    {
        sPcFileHandle = sh_openFile("d:\\Emulators\\No$Debugger 3.0\\DSI-1.SD", SH_OPEN_MODE_R_PLUS_B);
        return 0;
    }
    else if (pdrv == DEV_PC2)
    {
        rtos_createEvent(&sSemihostingCommandDoneEvent);
        rtos_disableIrqMask(RTOS_IRQ_GBA_IREQ);
        rtos_ackIrqMask(RTOS_IRQ_GBA_IREQ);
        rtos_setIrqFunc(RTOS_IRQ_GBA_IREQ, gbaIrq);
        rtos_enableIrqMask(RTOS_IRQ_GBA_IREQ);
        rtos_createMutex(&sSemihostingMutex);
        return 0;
    }

    return STA_NOINIT;
}

/*-----------------------------------------------------------------------*/
/* Read Sector(s)                                                        */
/*-----------------------------------------------------------------------*/

 DRESULT disk_read (
    BYTE pdrv,		/* Physical drive nmuber to identify the drive */
    BYTE *buff,		/* Data buffer to store read data */
    DWORD sector,	/* Start sector in LBA */
    UINT count		/* Number of sectors to read */
)
{
    if (pdrv == DEV_FAT)
    {
        return dldi_readSectors(buff, sector, count) ? RES_OK : RES_ERROR;
    }
    else if (Environment::IsDsiMode() && pdrv == DEV_SD)
    {
        return dsisd_readSectors(buff, sector, count) == 0u ? RES_OK : RES_ERROR;
    }
    else if (pdrv == DEV_PC)
    {
        sh_seekFile(sPcFileHandle, sector * 512);
        sh_readFile(sPcFileHandle, buff, count * 512);
        return RES_OK;
    }
    else if (pdrv == DEV_PC2)
    {
        DRESULT result = RES_OK;
        rtos_lockMutex(&sSemihostingMutex);
        {
            rtos_clearEvent(&sSemihostingCommandDoneEvent);
            u32 agbMem = *(u32*)0x027FFF7C;
            *(vu16*)(agbMem + 0x10002) = 1;
            *(vu32*)(agbMem + 0x10004) = sector;
            *(vu32*)(agbMem + 0x10008) = count;
            *(vu16*)(agbMem + 0x10000) = 0x55;
            rtos_waitEvent(&sSemihostingCommandDoneEvent, false, true);
            if (*(vu16*)(agbMem + 0x10000) != 0xAA)
            {
                result = RES_ERROR;
            }
            else
            {
                memcpy(buff, (const void*)(agbMem + 0x10020), count * 512);
            }
        }
        rtos_unlockMutex(&sSemihostingMutex);
        return result;
    }

    return RES_PARERR;
}

/*-----------------------------------------------------------------------*/
/* Write Sector(s)                                                       */
/*-----------------------------------------------------------------------*/

#if FF_FS_READONLY == 0

 DRESULT disk_write (
    BYTE pdrv,			/* Physical drive nmuber to identify the drive */
    const BYTE *buff,	/* Data to be written */
    DWORD sector,		/* Start sector in LBA */
    UINT count			/* Number of sectors to write */
)
{
    if (pdrv == DEV_FAT)
    {
        return dldi_writeSectors(buff, sector, count) ? RES_OK : RES_ERROR;
    }
    else if (Environment::IsDsiMode() && pdrv == DEV_SD)
    {
        constexpr u32 kSdmmcErrWriteProt = 22u; // SDMMC_ERR_WRITE_PROT
        const u32 err = dsisd_writeSectors(buff, sector, count);
        if (err == 0u)
            return RES_OK;
        if (err == kSdmmcErrWriteProt)
            return RES_WRPRT;
        return RES_ERROR;
    }
    else if (pdrv == DEV_PC)
    {
        sh_seekFile(sPcFileHandle, sector * 512);
        sh_writeFile(sPcFileHandle, buff, count * 512);
        return RES_OK;
    }
    else if (pdrv == DEV_PC2)
    {
        DRESULT result;
        rtos_lockMutex(&sSemihostingMutex);
        {
            rtos_clearEvent(&sSemihostingCommandDoneEvent);
            u32 agbMem = *(u32*)0x027FFF7C;
            memcpy((void*)(agbMem + 0x10020), buff, count * 512);
            *(vu16*)(agbMem + 0x10002) = 2;
            *(vu32*)(agbMem + 0x10004) = sector;
            *(vu32*)(agbMem + 0x10008) = count;
            *(vu16*)(agbMem + 0x10000) = 0x55;
            rtos_waitEvent(&sSemihostingCommandDoneEvent, false, true);
            if (*(vu16*)(agbMem + 0x10000) != 0xAA)
            {
                result = RES_ERROR;
            }
            else
            {
                result = RES_OK;
            }
        }
        rtos_unlockMutex(&sSemihostingMutex);
        return result;
    }

    return RES_PARERR;
}

#endif


/*-----------------------------------------------------------------------*/
/* Miscellaneous Functions                                               */
/*-----------------------------------------------------------------------*/

static bool isValidDrive(BYTE pdrv)
{
    return pdrv == DEV_FAT
        || (Environment::IsDsiMode() && pdrv == DEV_SD)
        || pdrv == DEV_PC
        || pdrv == DEV_PC2;
}

 DRESULT disk_ioctl (
    BYTE pdrv,		/* Physical drive nmuber (0..) */
    BYTE cmd,		/* Control code */
    void *buff		/* Buffer to send/receive control data */
)
{
    if (!isValidDrive(pdrv))
        return RES_PARERR;

    switch (cmd)
    {
        case CTRL_SYNC:
            if (pdrv == DEV_FAT)
                // DLDI lacks a hardware flush barrier; dldi_sync checks insertion + clearStatus only.
                return dldi_sync() ? RES_OK : RES_ERROR;
            if (pdrv == DEV_SD)
                // DSi SD sync checks TMIO_cardDetected(), initialized dev->type, and CMD13 status.
                return dsisd_sync() == 0u ? RES_OK : RES_ERROR;
            return RES_OK;

        case GET_SECTOR_SIZE:
            if (!buff)
                return RES_PARERR;
            *static_cast<WORD*>(buff) = 512;
            return RES_OK;

        case GET_BLOCK_SIZE:
            if (!buff)
                return RES_PARERR;
            *static_cast<DWORD*>(buff) = 1;
            return RES_OK;

        default:
            return RES_PARERR;
    }
}

