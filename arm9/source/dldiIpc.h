#pragma once

bool dldi_init();

#ifdef __cplusplus
extern "C" {
#endif

bool dldi_readSectors(void* buffer, u32 sector, u32 count);
bool dldi_writeSectors(const void* buffer, u32 sector, u32 count);
bool dldi_sync(void);

#ifdef __cplusplus
}
#endif
