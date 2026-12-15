#pragma once

void dsisd_init();

#ifdef __cplusplus
extern "C" {
#endif

u32 dsisd_readSectors(void* buffer, u32 sector, u32 count);
u32 dsisd_writeSectors(const void* buffer, u32 sector, u32 count);
u32 dsisd_sync(void);

#ifdef __cplusplus
}
#endif
