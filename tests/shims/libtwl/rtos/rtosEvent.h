#pragma once
typedef struct { int dummy; } rtos_event_t;
static inline void rtos_createEvent(rtos_event_t*) { }
static inline void rtos_signalEvent(rtos_event_t*) { }
static inline void rtos_waitEvent(rtos_event_t*, bool, bool) { }
static inline void rtos_clearEvent(rtos_event_t*) { }
