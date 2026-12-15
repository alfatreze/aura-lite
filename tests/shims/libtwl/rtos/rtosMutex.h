#pragma once
#include <mutex>

typedef struct rtos_mutex_t
{
    std::mutex* impl = nullptr;
} rtos_mutex_t;

static inline void rtos_createMutex(rtos_mutex_t* mutex)
{
    if (!mutex->impl)
        mutex->impl = new std::mutex();
}

static inline void rtos_lockMutex(rtos_mutex_t* mutex)
{
    if (!mutex->impl)
        mutex->impl = new std::mutex();
    mutex->impl->lock();
}

static inline void rtos_unlockMutex(rtos_mutex_t* mutex)
{
    if (mutex->impl)
        mutex->impl->unlock();
}
