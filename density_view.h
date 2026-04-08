#pragma once

#include <gui/view.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct DensityView DensityView;

/** Allocate the density gauge view */
DensityView* density_view_alloc(void);

/** Free the density gauge view */
void density_view_free(DensityView* view);

/** Get the underlying View* for ViewDispatcher */
View* density_view_get_view(DensityView* view);

/** Update displayed density value (0–100) */
void density_view_set_density(DensityView* view, uint32_t density);

/** Update displayed RSSI value */
void density_view_set_rssi(DensityView* view, float rssi);

/** Update displayed event count */
void density_view_set_event_count(DensityView* view, uint32_t count);

/** Update elapsed scan time */
void density_view_set_elapsed(DensityView* view, uint32_t elapsed_sec);

#ifdef __cplusplus
}
#endif
