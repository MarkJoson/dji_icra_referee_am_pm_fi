#include <stdint.h>

#include "fi/fi_app.h"
#include "mock_fi_hal.h"

void _init(void) {}
void _fini(void) {}

int main(void)
{
    static mock_fi_hal_t mock;
    static fi_app_t app;

    mock_fi_hal_init(&mock);
    fi_app_init(&app, mock_fi_hal_ops(&mock));
    (void)fi_app_start(&app);
    for (;;) {
        mock_fi_hal_advance(&mock, 10u);
        (void)fi_app_poll(&app, mock.now_ms);
    }
}
