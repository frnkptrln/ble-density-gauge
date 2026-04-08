#include "ble_density_gauge.h"
#include "density_scanner.h"
#include "density_view.h"

#include <furi.h>
#include <furi_hal.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>

/* ── App state ────────────────────────────────────────────── */

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    DensityView* density_view;
    DensityScanner* scanner;
} BleDensityGaugeApp;

/* ── ViewDispatcher callbacks ─────────────────────────────── */

static bool app_back_event_callback(void* context) {
    UNUSED(context);
    /* Returning false tells ViewDispatcher to stop (exit app) */
    return false;
}

/**
 * Tick callback — called every BLE_DENSITY_TICK_INTERVAL_MS.
 * Reads scanner state and pushes to the view.
 */
static void app_tick_callback(void* context) {
    BleDensityGaugeApp* app = context;
    furi_assert(app);

    uint32_t density = density_scanner_get_density(app->scanner);
    float rssi = density_scanner_get_peak_rssi(app->scanner);
    uint32_t events = density_scanner_get_event_count(app->scanner);
    uint32_t elapsed = density_scanner_get_elapsed_sec(app->scanner);

    density_view_set_density(app->density_view, density);
    density_view_set_rssi(app->density_view, rssi);
    density_view_set_event_count(app->density_view, events);
    density_view_set_elapsed(app->density_view, elapsed);
}

/* ── App lifecycle ────────────────────────────────────────── */

static BleDensityGaugeApp* app_alloc(void) {
    BleDensityGaugeApp* app = malloc(sizeof(BleDensityGaugeApp));

    /* GUI */
    app->gui = furi_record_open(RECORD_GUI);

    /* ViewDispatcher */
    app->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, app_back_event_callback);
    view_dispatcher_set_tick_event_callback(
        app->view_dispatcher, app_tick_callback, BLE_DENSITY_TICK_INTERVAL_MS);
    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);

    /* Density gauge view */
    app->density_view = density_view_alloc();
    view_dispatcher_add_view(
        app->view_dispatcher,
        BleDensityViewGauge,
        density_view_get_view(app->density_view));

    /* Scanner */
    app->scanner = density_scanner_alloc();

    FURI_LOG_I(BLE_DENSITY_TAG, "App allocated");
    return app;
}

static void app_free(BleDensityGaugeApp* app) {
    furi_assert(app);

    FURI_LOG_I(BLE_DENSITY_TAG, "Freeing app");

    /* Stop scanner first */
    density_scanner_stop(app->scanner);
    density_scanner_free(app->scanner);

    /* Remove and free view */
    view_dispatcher_remove_view(app->view_dispatcher, BleDensityViewGauge);
    density_view_free(app->density_view);

    /* Free dispatcher and close GUI */
    view_dispatcher_free(app->view_dispatcher);
    furi_record_close(RECORD_GUI);
    app->gui = NULL;

    free(app);
}

/* ── Entry point ──────────────────────────────────────────── */

int32_t ble_density_gauge_app(void* args) {
    UNUSED(args);

    FURI_LOG_I(BLE_DENSITY_TAG, "=== BLE Density Gauge starting ===");

    BleDensityGaugeApp* app = app_alloc();

    /* Switch to gauge view */
    view_dispatcher_switch_to_view(app->view_dispatcher, BleDensityViewGauge);

    /* Start the scanner thread */
    density_scanner_start(app->scanner);

    /* Run the event loop (blocks until back is pressed) */
    view_dispatcher_run(app->view_dispatcher);

    /* Clean up */
    app_free(app);

    FURI_LOG_I(BLE_DENSITY_TAG, "=== BLE Density Gauge exited ===");
    return 0;
}
