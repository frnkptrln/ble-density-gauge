#pragma once

#include <furi.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/view.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BLE_DENSITY_TAG "BleDensity"

/* Scanning parameters */
#define BLE_DENSITY_SCAN_WINDOW_SEC   60    /* Rolling window in seconds */
#define BLE_DENSITY_CHANNEL_DWELL_MS  50    /* Time spent on each channel (ms) */
#define BLE_DENSITY_RSSI_SAMPLES      10    /* RSSI samples per channel dwell */
#define BLE_DENSITY_RSSI_THRESHOLD   -90.0f /* Noise floor threshold (dBm) */
#define BLE_DENSITY_MAX_SCALE        100    /* Max gauge scale value */
#define BLE_DENSITY_TICK_INTERVAL_MS 500    /* UI update interval (ms) */

/* BLE advertising PHY channels (HCI LE Receiver Test expects 0–39 index where freq = 2402 + 2*N)
 * Ch 37 (2402 MHz) -> index 0
 * Ch 38 (2426 MHz) -> index 12
 * Ch 39 (2480 MHz) -> index 39
 */
#define BLE_ADV_CHANNEL_37  0
#define BLE_ADV_CHANNEL_38  12
#define BLE_ADV_CHANNEL_39  39

/* View IDs */
typedef enum {
    BleDensityViewGauge = 0,
} BleDensityViewId;

/* Custom events */
typedef enum {
    BleDensityEventDensityUpdated = 0,
} BleDensityCustomEvent;

#ifdef __cplusplus
}
#endif
