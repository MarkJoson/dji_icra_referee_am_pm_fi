#include <stdint.h>

#include "am/am_app.h"
#include "mock_am_hal.h"

void _init(void) {}
void _fini(void) {}

int main(void)
{
    static mock_am_hal_t mock;
    static am_app_t app;

    mock_am_hal_init(&mock);
    am_app_init(&app, mock_am_hal_ops(&mock));
    (void)am_app_start(&app);
    for (;;) {
        mock_am_hal_advance(&mock, 10u);
        (void)am_app_poll(&app, mock.now_ms);
    }
}
