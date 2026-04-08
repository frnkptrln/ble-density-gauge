#pragma once

#include <furi.h>
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct DensityScanner DensityScanner;

/** Callback invoked when density value is updated */
typedef void (*DensityScannerCallback)(void* context);

/** Allocate scanner instance */
DensityScanner* density_scanner_alloc(void);

/** Free scanner instance */
void density_scanner_free(DensityScanner* scanner);

/** Set callback for density updates */
void density_scanner_set_callback(
    DensityScanner* scanner,
    DensityScannerCallback callback,
    void* context);

/** Start scanning (launches background thread) */
void density_scanner_start(DensityScanner* scanner);

/** Stop scanning (joins background thread) */
void density_scanner_stop(DensityScanner* scanner);

/** Get current density estimate (0–100+) */
uint32_t density_scanner_get_density(DensityScanner* scanner);

/** Get peak RSSI from latest scan cycle (dBm) */
float density_scanner_get_peak_rssi(DensityScanner* scanner);

/** Get total events in current window */
uint32_t density_scanner_get_event_count(DensityScanner* scanner);

/** Get elapsed scan time in seconds */
uint32_t density_scanner_get_elapsed_sec(DensityScanner* scanner);

#ifdef __cplusplus
}
#endif
