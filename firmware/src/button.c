#include "button.h"

#include <stdio.h>

#include "freertos/queue.h"
#include "freertos/task.h"
#include "driver/gpio.h"

#include "board.h"

#define POLL_MS 20

static QueueHandle_t s_events;

static void post(button_event_t ev)
{
    xQueueSend(s_events, &ev, 0);
    printf("EVT BTN %s\n", ev == BUTTON_SHORT ? "SHORT" : "LONG");
    fflush(stdout);
}

static void button_task(void *arg)
{
    TickType_t pressed_at = 0;
    bool pressed = false, long_sent = false;
    for (;;) {
        bool down = gpio_get_level(BOARD_USER_BTN) == 0;  // active low
        TickType_t now = xTaskGetTickCount();
        if (down && !pressed) {
            pressed = true;
            long_sent = false;
            pressed_at = now;
        } else if (down && !long_sent && now - pressed_at >= pdMS_TO_TICKS(BUTTON_LONG_MS)) {
            long_sent = true;
            post(BUTTON_LONG);
        } else if (!down && pressed) {
            pressed = false;
            if (!long_sent) {
                post(BUTTON_SHORT);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
}

void button_init(void)
{
    const gpio_config_t io = {
        .pin_bit_mask = 1ULL << BOARD_USER_BTN,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,  // R7 10k on board, C13 100nF debounce
    };
    gpio_config(&io);
    s_events = xQueueCreate(4, sizeof(button_event_t));
    xTaskCreate(button_task, "btn", 2048, NULL, 5, NULL);
}

void button_flush(void)
{
    xQueueReset(s_events);
}

button_event_t button_wait(TickType_t timeout)
{
    button_event_t ev;
    return xQueueReceive(s_events, &ev, timeout) == pdTRUE ? ev : BUTTON_NONE;
}
