#pragma once

#include "freertos/FreeRTOS.h"

#define BUTTON_LONG_MS 2000

typedef enum {
    BUTTON_NONE,   // timeout
    BUTTON_SHORT,  // pressed and released within BUTTON_LONG_MS
    BUTTON_LONG,   // held for BUTTON_LONG_MS (reported while still held)
} button_event_t;

void button_init(void);
// Drop presses that happened before the caller started to listen.
void button_flush(void);
button_event_t button_wait(TickType_t timeout);
