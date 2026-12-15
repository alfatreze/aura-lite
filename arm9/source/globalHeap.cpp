#include "common.h"
#include <string.h>
#include <nds/system.h>
#include <libtwl/rtos/rtosMutex.h>
#include <libtwl/rtos/rtosThread.h>
#include "core/heap/tlsf.h"
#include "globalHeap.h"

static tlsf_t sHeap = nullptr;
static rtos_mutex_t sHeapMutex;

static inline bool canLockHeapMutex()
{
    return rtos_getCurThread() != nullptr;
}

extern "C" void* malloc(size_t size)
{
    if (!sHeap)
        heap_init();

    void* result;
    if (canLockHeapMutex())
    {
        rtos_lockMutex(&sHeapMutex);
        result = tlsf_malloc(sHeap, size);
        rtos_unlockMutex(&sHeapMutex);
    }
    else
    {
        result = tlsf_malloc(sHeap, size);
    }
    return result;
}

extern "C" void* _malloc_r(struct _reent *, size_t size)
{
    return malloc(size);
}

extern "C" void free(void* ptr)
{
    if (!ptr || !sHeap)
        return;

    if (canLockHeapMutex())
    {
        rtos_lockMutex(&sHeapMutex);
        tlsf_free(sHeap, ptr);
        rtos_unlockMutex(&sHeapMutex);
    }
    else
    {
        tlsf_free(sHeap, ptr);
    }
}

extern "C" void _free_r(struct _reent *, void* ptr)
{
    free(ptr);
}

extern "C" void* realloc(void* ptr, size_t size)
{
    if (!sHeap)
        heap_init();

    void* result;
    if (canLockHeapMutex())
    {
        rtos_lockMutex(&sHeapMutex);
        result = tlsf_realloc(sHeap, ptr, size);
        rtos_unlockMutex(&sHeapMutex);
    }
    else
    {
        result = tlsf_realloc(sHeap, ptr, size);
    }
    return result;
}

extern "C" void* memalign(size_t alignment, size_t size)
{
    if (!sHeap)
        heap_init();

    void* result;
    if (canLockHeapMutex())
    {
        rtos_lockMutex(&sHeapMutex);
        result = tlsf_memalign(sHeap, alignment, size);
        rtos_unlockMutex(&sHeapMutex);
    }
    else
    {
        result = tlsf_memalign(sHeap, alignment, size);
    }
    return result;
}

extern "C" void* calloc(size_t num, size_t size)
{
    void* result = malloc(num * size);
    if (result)
    {
        memset(result, 0, num * size);
    }
    return result;
}

void* operator new(std::size_t blocksize)
{
    return malloc(blocksize);
}

void* operator new(std::size_t size, std::align_val_t al)
{
    return memalign(static_cast<std::size_t>(al), size);
}

void* operator new[](std::size_t blocksize)
{
    return malloc(blocksize);
}

void* operator new[](std::size_t size, std::align_val_t al)
{
    return memalign(static_cast<std::size_t>(al), size);
}

void operator delete(void* ptr)
{
    free(ptr);
}

void operator delete(void* ptr, std::align_val_t align)
{
    free(ptr);
}

void operator delete(void* ptr, std::size_t size, std::align_val_t align)
{
    free(ptr);
}

void operator delete[](void* ptr)
{
    free(ptr);
}

void operator delete[](void* ptr, std::align_val_t align)
{
    free(ptr);
}

void operator delete[](void* ptr, std::size_t size, std::align_val_t align)
{
    free(ptr);
}

void heap_init()
{
    if (sHeap)
        return;
    rtos_createMutex(&sHeapMutex);
    u32 heapStart = (u32)getHeapStart();
    heapStart = (heapStart + 31) & ~31;
    u32 heapEnd = (u32)getHeapLimit() - 0x4000; // for some reason getHeapLimit overlaps with dtcm at the very end
    heapEnd = heapEnd & ~31;
    u32 tlsfSize = tlsf_size();
    memset((void*)heapStart, 0, tlsfSize);
    memset((u8*)heapStart + tlsfSize, 0xA5, heapEnd - heapStart - tlsfSize);
    sHeap = tlsf_create_with_pool((void*)heapStart, heapEnd - heapStart);
}

static void dumpWalker(void* ptr, size_t size, int used, void* user)
{
    bool printUsed = (bool)user;
    if (printUsed == used)
        LOG_DEBUG("0x%p - 0x%x\n", ptr, size);
}

void heap_dump()
{
    auto pool = tlsf_get_pool(sHeap);
    LOG_DEBUG("== Heap dump ==\n");
    LOG_DEBUG("=== used ===\n");
    LOG_DEBUG("addr - size\n");
    tlsf_walk_pool(pool, dumpWalker, (void*)true);
    LOG_DEBUG("=== free ===\n");
    LOG_DEBUG("addr - size\n");
    tlsf_walk_pool(tlsf_get_pool(sHeap), dumpWalker, (void*)false);
}