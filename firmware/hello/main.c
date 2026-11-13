// Test firmware: a line in UART0 once per second.
#include <stdio.h>
#include "pico/stdlib.h"

int main(void) {
    stdio_init_all();  // UART0, GP0/GP1, 115200 (default for pico2_w)
    uint32_t n = 0;
    while (true) {
        printf("hello iPod probe: n=%lu t=%llu us\n",
               (unsigned long)n++, (unsigned long long)time_us_64());
        sleep_ms(1000);
    }
}
