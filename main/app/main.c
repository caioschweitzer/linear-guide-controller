#include "app_controller.h"

static app_controller_t g_app;

void app_main(void) {
    app_controller_create(&g_app);
    g_app.init(&g_app);
    g_app.start(&g_app);
}
