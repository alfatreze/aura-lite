#pragma once
#include <mutex>

// Keep the host lock alive exactly as long as its containing test fixture.
struct rtos_mutex_t
{
    std::mutex impl;
};

static inline void rtos_createMutex(rtos_mutex_t*) {}

static inline void rtos_lockMutex(rtos_mutex_t* mutex)
{
    mutex->impl.lock();
}

static inline void rtos_unlockMutex(rtos_mutex_t* mutex)
{
    mutex->impl.unlock();
}
