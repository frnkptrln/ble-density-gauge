#include "density_scanner.h"
#include "ble_density_gauge.h"

#include <furi.h>
#include <furi_hal_bt.h>

#define SCANNER_THREAD_STACK_SIZE (1024)
#define SCANNER_THREAD_NAME       "BleDensityScan"

/* Rolling window: 60 one-second bins */
#define WINDOW_BINS BLE_DENSITY_SCAN_WINDOW_SEC

/* BLE advertising channels to cycle through */
static const uint8_t adv_channels[] = {
    BLE_ADV_CHANNEL_37,
    BLE_ADV_CHANNEL_38,
    BLE_ADV_CHANNEL_39,
};
#define NUM_ADV_CHANNELS (sizeof(adv_channels) / sizeof(adv_channels[0]))

struct DensityScanner {
    FuriThread* thread;
    FuriMutex* mutex;
    volatile bool running;

    /* Callback */
    DensityScannerCallback callback;
    void* callback_context;

    /* Rolling window bins — each bin holds event count for that second */
    uint16_t bins[WINDOW_BINS];
    uint32_t current_bin;      /* Index into bins[] */
    uint32_t total_events;     /* Sum of all bins */
    uint32_t start_tick;       /* Tick when scanning started */

    /* Computed values */
    uint32_t density;          /* 0–100+ scaled density */
    float peak_rssi;           /* Strongest signal in latest cycle */
    uint32_t event_count;      /* Total events in window */
};

/**
 * Sample RSSI on a given BLE channel.
 * Returns the number of "events" (RSSI readings above noise threshold).
 */
static uint32_t scanner_sample_channel(DensityScanner* scanner, uint8_t channel, float* out_peak) {
    UNUSED(scanner);
    uint32_t events = 0;
    float local_peak = -127.0f;

    /* Start raw RX on the specified channel */
    furi_hal_bt_start_rx(channel);

    for(int i = 0; i < BLE_DENSITY_RSSI_SAMPLES; i++) {
        /* Small delay between samples to catch different advertisements */
        furi_delay_ms(BLE_DENSITY_CHANNEL_DWELL_MS / BLE_DENSITY_RSSI_SAMPLES);

        float rssi = furi_hal_bt_get_rssi();

        if(rssi < 0.0f && rssi > -120.0f) {
            if(rssi > local_peak) {
                local_peak = rssi;
            }
            if(rssi > BLE_DENSITY_RSSI_THRESHOLD) {
                events++;
            }
        }
    }

    /* Stop RX */
    furi_hal_bt_stop_rx();

    if(out_peak && local_peak > *out_peak) {
        *out_peak = local_peak;
    }

    return events;
}

/**
 * Compute density from the rolling window.
 * Uses logarithmic scaling: density = min(100, 20 * ln(1 + total_events))
 */
static uint32_t scanner_compute_density(DensityScanner* scanner) {
    /* Count total events across all bins */
    uint32_t total = 0;
    uint32_t active_bins = 0;

    for(uint32_t i = 0; i < WINDOW_BINS; i++) {
        total += scanner->bins[i];
        if(scanner->bins[i] > 0) {
            active_bins++;
        }
    }

    scanner->total_events = total;
    scanner->event_count = total;

    if(total == 0) {
        return 0;
    }

    /*
     * Density formula:
     * Base = total events weighted by coverage (active_bins / WINDOW_BINS)
     * Apply log scaling to compress high values into 0–100 range
     *
     * The idea: 1 event/sec across all bins ≈ 1 device nearby
     * 10 events/sec ≈ ~5-10 devices
     * 100+ events/sec ≈ crowded space
     */
    float coverage = (float)active_bins / (float)WINDOW_BINS;
    float rate = (float)total / (float)(active_bins > 0 ? active_bins : 1);

    /* Logarithmic mapping: feels natural on the gauge */
    /* ln(1 + rate * coverage * 5) * 25 gives nice spread */
    float raw = rate * coverage * 5.0f;

    /* Simple log approximation without math.h:
     * ln(1+x) ≈ x for small x, approaches ln(x) for large x
     * We use a piecewise approximation */
    float log_val;
    if(raw < 1.0f) {
        log_val = raw; /* Linear region */
    } else if(raw < 10.0f) {
        log_val = 1.0f + (raw - 1.0f) * 0.5f; /* Transition */
    } else if(raw < 100.0f) {
        log_val = 5.5f + (raw - 10.0f) * 0.1f; /* Logarithmic */
    } else {
        log_val = 14.5f + (raw - 100.0f) * 0.02f; /* Saturation */
    }

    uint32_t density = (uint32_t)(log_val * 7.0f);
    if(density > BLE_DENSITY_MAX_SCALE) {
        density = BLE_DENSITY_MAX_SCALE;
    }

    return density;
}

/**
 * Scanner thread main function.
 * Continuously hops across BLE advertising channels, samples RSSI,
 * and updates the rolling window.
 */
static int32_t scanner_thread(void* context) {
    DensityScanner* scanner = context;
    furi_assert(scanner);

    FURI_LOG_I(BLE_DENSITY_TAG, "Scanner thread started");

    scanner->start_tick = furi_get_tick();
    uint32_t last_bin_tick = scanner->start_tick;
    uint8_t channel_idx = 0;

    while(scanner->running) {
        float cycle_peak = -127.0f;
        uint32_t cycle_events = 0;

        /* Sample current advertising channel */
        uint32_t events = scanner_sample_channel(
            scanner, adv_channels[channel_idx], &cycle_peak);
        cycle_events += events;

        /* Advance to next channel */
        channel_idx = (channel_idx + 1) % NUM_ADV_CHANNELS;

        /* Check if we need to advance the time bin (every ~1 second) */
        uint32_t now = furi_get_tick();
        uint32_t elapsed_ms = (now - last_bin_tick) * 1000 / furi_kernel_get_tick_frequency();

        if(elapsed_ms >= 1000) {
            furi_check(furi_mutex_acquire(scanner->mutex, FuriWaitForever) == FuriStatusOk);

            /* Advance bin pointer */
            scanner->current_bin = (scanner->current_bin + 1) % WINDOW_BINS;
            /* Clear the new bin (overwrite oldest data) */
            scanner->bins[scanner->current_bin] = 0;

            last_bin_tick = now;

            furi_check(furi_mutex_release(scanner->mutex) == FuriStatusOk);
        }

        /* Add events to current bin */
        furi_check(furi_mutex_acquire(scanner->mutex, FuriWaitForever) == FuriStatusOk);

        scanner->bins[scanner->current_bin] += cycle_events;

        /* Update computed values */
        scanner->density = scanner_compute_density(scanner);
        if(cycle_peak > scanner->peak_rssi) {
            scanner->peak_rssi = cycle_peak;
        }

        furi_check(furi_mutex_release(scanner->mutex) == FuriStatusOk);

        /* Notify callback if density was updated */
        if(scanner->callback && cycle_events > 0) {
            scanner->callback(scanner->callback_context);
        }

        /* Brief yield to prevent hogging CPU */
        furi_delay_ms(5);
    }

    FURI_LOG_I(BLE_DENSITY_TAG, "Scanner thread stopped");
    return 0;
}

/* ── Public API ─────────────────────────────────────────────── */

DensityScanner* density_scanner_alloc(void) {
    DensityScanner* scanner = malloc(sizeof(DensityScanner));
    memset(scanner, 0, sizeof(DensityScanner));

    scanner->mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    scanner->peak_rssi = -127.0f;

    scanner->thread = furi_thread_alloc_ex(
        SCANNER_THREAD_NAME, SCANNER_THREAD_STACK_SIZE, scanner_thread, scanner);

    return scanner;
}

void density_scanner_free(DensityScanner* scanner) {
    furi_assert(scanner);

    if(scanner->running) {
        density_scanner_stop(scanner);
    }

    furi_thread_free(scanner->thread);
    furi_mutex_free(scanner->mutex);
    free(scanner);
}

void density_scanner_set_callback(
    DensityScanner* scanner,
    DensityScannerCallback callback,
    void* context) {
    furi_assert(scanner);
    scanner->callback = callback;
    scanner->callback_context = context;
}

void density_scanner_start(DensityScanner* scanner) {
    furi_assert(scanner);

    FURI_LOG_I(BLE_DENSITY_TAG, "Starting scanner");

    /* Stop normal BLE advertising to allow free use of radio */
    furi_hal_bt_stop_advertising();

    /* Reset state */
    furi_check(furi_mutex_acquire(scanner->mutex, FuriWaitForever) == FuriStatusOk);
    memset(scanner->bins, 0, sizeof(scanner->bins));
    scanner->current_bin = 0;
    scanner->total_events = 0;
    scanner->density = 0;
    scanner->peak_rssi = -127.0f;
    scanner->event_count = 0;
    furi_check(furi_mutex_release(scanner->mutex) == FuriStatusOk);

    scanner->running = true;
    furi_thread_start(scanner->thread);
}

void density_scanner_stop(DensityScanner* scanner) {
    furi_assert(scanner);

    FURI_LOG_I(BLE_DENSITY_TAG, "Stopping scanner");

    scanner->running = false;
    furi_thread_join(scanner->thread);

    /* Restore normal BLE advertising */
    furi_hal_bt_start_advertising();
}

uint32_t density_scanner_get_density(DensityScanner* scanner) {
    furi_assert(scanner);

    furi_check(furi_mutex_acquire(scanner->mutex, FuriWaitForever) == FuriStatusOk);
    uint32_t val = scanner->density;
    furi_check(furi_mutex_release(scanner->mutex) == FuriStatusOk);

    return val;
}

float density_scanner_get_peak_rssi(DensityScanner* scanner) {
    furi_assert(scanner);

    furi_check(furi_mutex_acquire(scanner->mutex, FuriWaitForever) == FuriStatusOk);
    float val = scanner->peak_rssi;
    furi_check(furi_mutex_release(scanner->mutex) == FuriStatusOk);

    return val;
}

uint32_t density_scanner_get_event_count(DensityScanner* scanner) {
    furi_assert(scanner);

    furi_check(furi_mutex_acquire(scanner->mutex, FuriWaitForever) == FuriStatusOk);
    uint32_t val = scanner->event_count;
    furi_check(furi_mutex_release(scanner->mutex) == FuriStatusOk);

    return val;
}

uint32_t density_scanner_get_elapsed_sec(DensityScanner* scanner) {
    furi_assert(scanner);

    if(scanner->start_tick == 0) return 0;

    uint32_t now = furi_get_tick();
    uint32_t elapsed = (now - scanner->start_tick) / furi_kernel_get_tick_frequency();
    return elapsed;
}
