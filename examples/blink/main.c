#include <stdio.h>
#include "pico/stdlib.h"
#include "vrts.h"

uint32_t stack1[256]; // Zwiększony stos
uint32_t stack2[256];

void task1() {
    while (1) {
        gpio_put(PICO_DEFAULT_LED_PIN, 1);
        // VRTS_delay(500000);
        // VRTS_delay(500000);
        busy_wait_ms(500);
        busy_wait_ms(500);
    }
}

void task2() {
    while (1) {
        // VRTS_delay(500000);
        busy_wait_ms(500);
        gpio_put(PICO_DEFAULT_LED_PIN, 0);
        // VRTS_delay(500000);
        busy_wait_ms(500);
    }
}

int main() {
    stdio_init_all();
    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);

    VRTS_thread(task1, stack1, 256);
    VRTS_thread(task2, stack2, 256);

    VRTS_Init();
}
