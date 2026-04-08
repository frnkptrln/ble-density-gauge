#include "density_view.h"
#include "ble_density_gauge.h"

#include <furi.h>
#include <gui/canvas.h>
#include <gui/elements.h>

/* ── Layout constants for 128×64 display ──────────────────── */

/* Tachometer arc geometry */
#define ARC_CENTER_X    64
#define ARC_CENTER_Y    43
#define ARC_RADIUS      26
#define ARC_INNER_R     22
#define NEEDLE_LEN      20
#define ARC_START_ANGLE 180  /* Left side (π) */
#define ARC_END_ANGLE     0  /* Right side (0) */

/* Tick marks */
#define NUM_MAJOR_TICKS  5  /* 0, 25, 50, 75, 100 */
#define TICK_OUTER       26
#define TICK_INNER       21
#define TICK_LABEL_R     15

/* Progress bar */
#define BAR_X            4
#define BAR_Y           57
#define BAR_W          120
#define BAR_H            6

/* Density level thresholds */
#define LEVEL_LOW       15
#define LEVEL_MED       40
#define LEVEL_HIGH      70

/* Smoothing factor for needle animation (0.0–1.0, lower = smoother) */
#define NEEDLE_SMOOTH   0.15f

/* ── View model ───────────────────────────────────────────── */

typedef struct {
    uint32_t density;        /* Target density 0–100 */
    float    display_density; /* Smoothed display value */
    float    rssi;
    uint32_t event_count;
    uint32_t elapsed_sec;
} DensityViewModel;

struct DensityView {
    View* view;
};

/* ── Trigonometry helpers (integer-friendly) ───────────────── */

/*
 * Sine lookup table for 0–90 degrees, scaled by 1024.
 * We only need the first quadrant; other quadrants derived by symmetry.
 */
static const int16_t sin_lut[] = {
    0,    18,   36,   54,   71,   89,  107,  125,  143,  160,   /* 0–9 */
    178,  195,  213,  230,  248,  265,  282,  299,  316,  333,   /* 10–19 */
    350,  367,  383,  400,  416,  432,  448,  464,  480,  496,   /* 20–29 */
    512,  527,  543,  558,  573,  588,  602,  617,  632,  646,   /* 30–39 */
    660,  674,  688,  702,  715,  728,  741,  754,  767,  779,   /* 40–49 */
    792,  804,  816,  827,  839,  850,  861,  872,  882,  893,   /* 50–59 */
    903,  912,  922,  931,  940,  949,  957,  966,  974,  982,   /* 60–69 */
    989,  996, 1004, 1010, 1017, 1023, 1029, 1035, 1040, 1045,   /* 70–79 */
    1050, 1054, 1058, 1062, 1066, 1069, 1072, 1075, 1078, 1080,  /* 80–89 */
    1024,                                                          /* 90 */
};

static int16_t fast_sin(int angle) {
    angle = angle % 360;
    if(angle < 0) angle += 360;

    int quadrant = angle / 90;
    int idx = angle % 90;

    int16_t val;
    switch(quadrant) {
    case 0:
        val = sin_lut[idx];
        break;
    case 1:
        val = sin_lut[90 - idx];
        break;
    case 2:
        val = -sin_lut[idx];
        break;
    case 3:
        val = -sin_lut[90 - idx];
        break;
    default:
        val = 0;
        break;
    }
    return val;
}

static int16_t fast_cos(int angle) {
    return fast_sin(angle + 90);
}

/* ── Drawing helpers ──────────────────────────────────────── */

/**
 * Draw the semicircular arc with tick marks.
 * Arc goes from 180° (left) to 0° (right), which is a top-half semicircle.
 */
static void draw_arc(Canvas* canvas) {
    /* Draw outer arc dots */
    for(int deg = 0; deg <= 180; deg += 2) {
        int angle = 180 - deg; /* Map 0→180° to left→right */
        int x = ARC_CENTER_X + (ARC_RADIUS * fast_cos(angle)) / 1024;
        int y = ARC_CENTER_Y - (ARC_RADIUS * fast_sin(angle)) / 1024;
        canvas_draw_dot(canvas, x, y);
    }

    /* Draw major tick marks and labels */
    const char* tick_labels[] = {"0", "", "50", "", "100"};
    for(int i = 0; i < NUM_MAJOR_TICKS; i++) {
        int deg = i * 45; /* 0, 45, 90, 135, 180 degrees for the ticks */
        int angle = 180 - deg;

        int x_outer = ARC_CENTER_X + (TICK_OUTER * fast_cos(angle)) / 1024;
        int y_outer = ARC_CENTER_Y - (TICK_OUTER * fast_sin(angle)) / 1024;
        int x_inner = ARC_CENTER_X + (TICK_INNER * fast_cos(angle)) / 1024;
        int y_inner = ARC_CENTER_Y - (TICK_INNER * fast_sin(angle)) / 1024;

        canvas_draw_line(canvas, x_inner, y_inner, x_outer, y_outer);

        /* Label position */
        int lx = ARC_CENTER_X + (TICK_LABEL_R * fast_cos(angle)) / 1024;
        int ly = ARC_CENTER_Y - (TICK_LABEL_R * fast_sin(angle)) / 1024;

        canvas_set_font(canvas, FontSecondary);
        canvas_draw_str_aligned(canvas, lx, ly, AlignCenter, AlignCenter, tick_labels[i]);
    }

    /* Draw minor tick marks */
    for(int i = 0; i < 20; i++) {
        if(i % 5 == 0) continue; /* Skip major ticks */
        int deg = i * 9; /* 20 minor ticks across 180° */
        int angle = 180 - deg;

        int x_outer = ARC_CENTER_X + (ARC_RADIUS * fast_cos(angle)) / 1024;
        int y_outer = ARC_CENTER_Y - (ARC_RADIUS * fast_sin(angle)) / 1024;
        int x_inner = ARC_CENTER_X + ((ARC_INNER_R + 2) * fast_cos(angle)) / 1024;
        int y_inner = ARC_CENTER_Y - ((ARC_INNER_R + 2) * fast_sin(angle)) / 1024;

        canvas_draw_line(canvas, x_inner, y_inner, x_outer, y_outer);
    }
}

/**
 * Draw the needle pointing at the current density value.
 * density 0 → 180° (left), density 100 → 0° (right)
 */
static void draw_needle(Canvas* canvas, float density) {
    if(density < 0) density = 0;
    if(density > 100) density = 100;

    /* Map density 0–100 to angle 180°–0° */
    int angle = 180 - (int)(density * 180.0f / 100.0f);

    int tip_x = ARC_CENTER_X + (NEEDLE_LEN * fast_cos(angle)) / 1024;
    int tip_y = ARC_CENTER_Y - (NEEDLE_LEN * fast_sin(angle)) / 1024;

    /* Draw needle line */
    canvas_draw_line(canvas, ARC_CENTER_X, ARC_CENTER_Y, tip_x, tip_y);

    /* Draw a second line offset by 1px for thickness */
    canvas_draw_line(canvas, ARC_CENTER_X, ARC_CENTER_Y + 1, tip_x, tip_y);

    /* Draw center hub */
    canvas_draw_disc(canvas, ARC_CENTER_X, ARC_CENTER_Y, 3);
}

/**
 * Draw the horizontal density bar at the bottom.
 */
static void draw_bar(Canvas* canvas, uint32_t density) {
    uint32_t capped = density > 100 ? 100 : density;

    /* Outer frame */
    canvas_draw_frame(canvas, BAR_X, BAR_Y, BAR_W, BAR_H);

    /* Filled portion */
    uint32_t fill_w = (capped * (BAR_W - 2)) / 100;
    if(fill_w > 0) {
        canvas_draw_box(canvas, BAR_X + 1, BAR_Y + 1, fill_w, BAR_H - 2);
    }
}

/**
 * Get density level label string.
 */
static const char* get_level_label(uint32_t density) {
    if(density < LEVEL_LOW) return "EMPTY";
    if(density < LEVEL_MED) return "LOW";
    if(density < LEVEL_HIGH) return "MEDIUM";
    return "PACKED";
}

/* ── View draw callback ──────────────────────────────────── */

static void density_view_draw_callback(Canvas* canvas, void* model) {
    DensityViewModel* m = model;
    furi_assert(m);

    canvas_clear(canvas);

    /* ── Title bar ── */
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 2, 10, "BLE DENSITY");

    /* Density level label on right */
    const char* level = get_level_label((uint32_t)m->display_density);
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str_aligned(canvas, 126, 10, AlignRight, AlignBottom, level);

    /* Separator line */
    canvas_draw_line(canvas, 0, 12, 128, 12);

    /* ── Tachometer ── */
    draw_arc(canvas);
    draw_needle(canvas, m->display_density);

    /* ── Status info ── */
    char buf[32];

    /* Event count — left side below arc */
    canvas_set_font(canvas, FontSecondary);
    snprintf(buf, sizeof(buf), "EVT:%lu", (unsigned long)m->event_count);
    canvas_draw_str(canvas, 2, 54, buf);

    /* RSSI — center */
    if(m->rssi > -127.0f) {
        snprintf(buf, sizeof(buf), "%.0fdBm", (double)m->rssi);
    } else {
        snprintf(buf, sizeof(buf), "--dBm");
    }
    canvas_draw_str_aligned(canvas, 64, 54, AlignCenter, AlignBottom, buf);

    /* Elapsed time — right side */
    snprintf(buf, sizeof(buf), "%lus", (unsigned long)m->elapsed_sec);
    canvas_draw_str_aligned(canvas, 126, 54, AlignRight, AlignBottom, buf);

    /* ── Bottom bar ── */
    draw_bar(canvas, (uint32_t)m->display_density);
}

/* ── View input callback ─────────────────────────────────── */

static bool density_view_input_callback(InputEvent* event, void* context) {
    UNUSED(context);
    /* Let Back button be handled by ViewDispatcher navigation */
    if(event->key == InputKeyBack) {
        return false;
    }
    return false;
}

/* ── Public API ───────────────────────────────────────────── */

DensityView* density_view_alloc(void) {
    DensityView* density_view = malloc(sizeof(DensityView));

    density_view->view = view_alloc();
    view_allocate_model(density_view->view, ViewModelTypeLocking, sizeof(DensityViewModel));

    view_set_draw_callback(density_view->view, density_view_draw_callback);
    view_set_input_callback(density_view->view, density_view_input_callback);

    /* Initialize model */
    with_view_model(
        density_view->view,
        DensityViewModel * m,
        {
            m->density = 0;
            m->display_density = 0.0f;
            m->rssi = -127.0f;
            m->event_count = 0;
            m->elapsed_sec = 0;
        },
        true);

    return density_view;
}

void density_view_free(DensityView* view) {
    furi_assert(view);
    view_free(view->view);
    free(view);
}

View* density_view_get_view(DensityView* view) {
    furi_assert(view);
    return view->view;
}

void density_view_set_density(DensityView* view, uint32_t density) {
    furi_assert(view);
    with_view_model(
        view->view,
        DensityViewModel * m,
        {
            m->density = density;
            /* Smooth needle movement */
            float target = (float)density;
            m->display_density += (target - m->display_density) * NEEDLE_SMOOTH;
        },
        true);
}

void density_view_set_rssi(DensityView* view, float rssi) {
    furi_assert(view);
    with_view_model(
        view->view, DensityViewModel * m, { m->rssi = rssi; }, true);
}

void density_view_set_event_count(DensityView* view, uint32_t count) {
    furi_assert(view);
    with_view_model(
        view->view, DensityViewModel * m, { m->event_count = count; }, true);
}

void density_view_set_elapsed(DensityView* view, uint32_t elapsed_sec) {
    furi_assert(view);
    with_view_model(
        view->view, DensityViewModel * m, { m->elapsed_sec = elapsed_sec; }, true);
}
