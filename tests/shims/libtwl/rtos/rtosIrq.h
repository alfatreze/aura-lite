#pragma once
#include <nds/ndstypes.h>
#define RTOS_IRQ_VBLANK (1u << 0)
#define RTOS_IRQ_GBA_IREQ (1u << 13)
typedef void (*rtos_irq_func_t)(u32 mask);
static inline int rtos_disableIrqs() { return 0; }
static inline void rtos_restoreIrqs(int) { }
static inline void rtos_disableIrqMask(u32) { }
static inline void rtos_enableIrqMask(u32) { }
static inline void rtos_ackIrqMask(u32) { }
static inline void rtos_setIrqFunc(u32, rtos_irq_func_t) { }
