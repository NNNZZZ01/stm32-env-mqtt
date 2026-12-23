#include "board.h"
int main(void) {
    board_init();
    station_start();
    vTaskStartScheduler();
    for (;;) {
    }
}
