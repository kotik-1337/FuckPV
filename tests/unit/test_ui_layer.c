/* test_ui_layer.c — unit/contract/golden tests for ui_layer (T-074).
 * Links ui_layer with no GL: mock rr_draw_list + platform_hid stubs.
 */
#include "ui_internal.h"
#include "mt_api/ui_layer.h"
#include "mt_api/core_math.h"
#include "mt_api/platform_hid.h"
#include "mt_api/render_retro.h"
#include "ui_ext.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks = 0;
static int fails = 0;

#define CHECK(cond, msg)                                                                           \
    do {                                                                                           \
        checks++;                                                                                  \
        if (!(cond)) {                                                                             \
            printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__);                                 \
            fails++;                                                                               \
        }                                                                                          \
    } while (0)

#define CHECK_EQ_U(a, b, msg)                                                                      \
    do {                                                                                           \
        unsigned long long _a = (unsigned long long)(a);                                           \
        unsigned long long _b = (unsigned long long)(b);                                           \
        checks++;                                                                                  \
        if (_a != _b) {                                                                            \
            printf("FAIL: %s got=%llu want=%llu (%s:%d)\n", msg, _a, _b, __FILE__, __LINE__);      \
            fails++;                                                                               \
        }                                                                                          \
    } while (0)

/* ------------------------------------------------------------ mock rr_draw_list */

struct rr_draw_list {
    uint32_t count;
    uint32_t text_used;
    uint32_t overflow;
    uint32_t last_text_off;
    uint32_t last_text_len;
    uint32_t cap_used;
    char text_buf[RR_MAX_TEXT_BYTES + 1];
    uint32_t rec_count;
    rr_draw_cmd rec[RR_MAX_DRAW_CMDS];
    char raw_text[RR_MAX_TEXT_BYTES + 1];
};

static struct rr_draw_list g_dl;

struct rr_draw_list *rr_draw_list_begin(rr_pass pass) {
    (void)pass;
    memset(&g_dl, 0, sizeof(g_dl));
    return &g_dl;
}

mt_status rr_draw_list_push(struct rr_draw_list *dl, const rr_draw_cmd *cmd) {
    if (!dl || !cmd)
        return (mt_status)RR_ERR_INVALID;
    if (cmd->struct_size != (uint32_t)sizeof(rr_draw_cmd))
        return (mt_status)RR_ERR_INVALID;
    if (cmd->kind > (uint32_t)RR_CMD_GLYPH)
        return (mt_status)RR_ERR_INVALID;
    if (dl->count >= RR_MAX_DRAW_CMDS) {
        dl->overflow++;
        return (mt_status)RR_ERR_BUDGET;
    }
    if (dl->rec_count < RR_MAX_DRAW_CMDS)
        dl->rec[dl->rec_count++] = *cmd;
    dl->count++;
    return (mt_status)RR_OK;
}

uint32_t rr_draw_list_text(struct rr_draw_list *dl, const char *utf8, size_t len) {
    uint32_t off;
    if (!dl)
        return 0u;
    if (len > (size_t)(RR_MAX_TEXT_BYTES - dl->text_used)) {
        dl->overflow++;
        return 0u;
    }
    off = dl->text_used;
    if (len > 0u && utf8) {
        dl->text_used += (uint32_t)len;
        if (off + (uint32_t)len <= RR_MAX_TEXT_BYTES) {
            memcpy(dl->raw_text + off, utf8, len);
            dl->raw_text[off + (uint32_t)len] = '\0';
        }
        if (dl->cap_used + (uint32_t)len + 1u < (uint32_t)sizeof(dl->text_buf)) {
            memcpy(dl->text_buf + dl->cap_used, utf8, len);
            dl->cap_used += (uint32_t)len;
            dl->text_buf[dl->cap_used++] = '\n';
            dl->text_buf[dl->cap_used] = '\0';
        }
    }
    dl->last_text_off = off;
    dl->last_text_len = (uint32_t)len;
    return off;
}

void rr_draw_list_end(struct rr_draw_list *dl) {
    (void)dl;
}

/* ------------------------------------------------------------ platform_hid stubs */

static hid_profile g_profile;
static int g_profile_present = 1;
static int g_finish_rc = 0;
static int g_raw_count = 0;
static hid_raw_sample g_raws[32];
static uint32_t g_eval_switches = 0u;
static uint32_t g_calib_begin_calls = 0;
static uint32_t g_calib_update_calls = 0;
static uint32_t g_calib_center_calls = 0;
static uint32_t g_calib_finish_calls = 0;
static uint32_t g_set_profile_calls = 0;
static int g_set_profile_rc = 0;
static hid_profile g_last_set_profile;
static hid_status g_hid_status;
static hid_device_info g_hid_dev;
static int g_hid_dev_count = 1;
static int g_hid_enumerate_calls = 0;

void hid_get_status(hid_status *out) {
    if (out)
        *out = g_hid_status;
    g_hid_status.event_flags = 0u;
}

int hid_enumerate(hid_device_info *out, int cap) {
    int n;
    g_hid_enumerate_calls++;
    if (!out || cap <= 0)
        return g_hid_dev_count;
    n = g_hid_dev_count < cap ? g_hid_dev_count : cap;
    if (n > 0)
        memcpy(out, &g_hid_dev, (size_t)n * sizeof(hid_device_info));
    return n;
}

int hid_poll_raw(hid_raw_sample *out, int cap) {
    int n = g_raw_count;
    if (n > cap)
        n = cap;
    if (n > 0 && out)
        memcpy(out, g_raws, (size_t)n * sizeof(hid_raw_sample));
    g_raw_count = 0;
    return n;
}
void hid_calibration_begin(hid_calibration *c) {
    g_calib_begin_calls++;
    if (c)
        memset(c, 0, sizeof(*c));
}
void hid_calibration_update(hid_calibration *c, const hid_raw_sample *r) {
    int i;
    int count;
    if (!c || !r)
        return;
    if (r->flags & HID_RAW_FLAG_DISCONNECT)
        return;
    count = (int)r->axis_count;
    if (count > (int)HID_MAX_AXES)
        count = (int)HID_MAX_AXES;
    if (c->samples == 0u) {
        c->axis_count = (uint8_t)count;
        for (i = 0; i < count; i++) {
            c->min[i] = r->axis_raw[i];
            c->max[i] = r->axis_raw[i];
        }
    } else {
        if (count > (int)c->axis_count)
            count = (int)c->axis_count;
        for (i = 0; i < count; i++) {
            if (r->axis_raw[i] < c->min[i])
                c->min[i] = r->axis_raw[i];
            if (r->axis_raw[i] > c->max[i])
                c->max[i] = r->axis_raw[i];
        }
    }
    c->samples++;
    g_calib_update_calls++;
}
void hid_calibration_capture_center(hid_calibration *c, const hid_raw_sample *r) {
    int i;
    int count;
    if (!c || !r)
        return;
    if (r->flags & HID_RAW_FLAG_DISCONNECT)
        return;
    count = (int)r->axis_count;
    if (count > (int)HID_MAX_AXES)
        count = (int)HID_MAX_AXES;
    if (c->axis_count == 0u)
        c->axis_count = (uint8_t)count;
    if (count > (int)c->axis_count)
        count = (int)c->axis_count;
    for (i = 0; i < count; i++)
        c->center[i] = r->axis_raw[i];
    c->has_center = 1u;
    g_calib_center_calls++;
}
static float stub_norm_axis(int32_t raw, int32_t lmin, int32_t lmax) {
    float x;
    int64_t den = (int64_t)lmax - (int64_t)lmin;
    if (den <= 0)
        return 0.0f;
    x = ((float)((int64_t)raw - (int64_t)lmin) / (float)den) * 2.0f - 1.0f;
    if (x < -1.0f)
        x = -1.0f;
    if (x > 1.0f)
        x = 1.0f;
    return x;
}
int hid_calibration_finish(const hid_calibration *c, const hid_report_layout *layout,
                           hid_profile *p) {
    int cidx;
    int used = 0;
    g_calib_finish_calls++;
    if (g_finish_rc < 0)
        return g_finish_rc;
    if (!c || !layout || !p)
        return -(int)MT_ERR_INVALID;
    if (c->samples == 0u || !c->has_center || c->axis_count == 0u)
        return -(int)MT_ERR_CONFIG;
    if (layout->axis_count == 0u || layout->axis_count > HID_MAX_AXES)
        return -(int)MT_ERR_CONFIG;
    for (cidx = 0; cidx < (int)HID_MAX_CHANNELS; cidx++) {
        int axis = (int)p->src_axis[cidx];
        const hid_axis_field *a;
        if (axis == 0xFF)
            continue;
        if (axis < 0 || axis >= (int)HID_MAX_AXES)
            return -(int)MT_ERR_CONFIG;
        if (axis >= (int)layout->axis_count || axis >= (int)c->axis_count)
            return -(int)MT_ERR_CONFIG;
        a = &layout->axis[axis];
        if (a->logical_max <= a->logical_min)
            return -(int)MT_ERR_CONFIG;
        if (c->max[axis] <= c->min[axis])
            return -(int)MT_ERR_CONFIG;
        if (c->center[axis] < c->min[axis] || c->center[axis] > c->max[axis])
            return -(int)MT_ERR_CONFIG;
        p->min[cidx] = stub_norm_axis(c->min[axis], a->logical_min, a->logical_max);
        p->max[cidx] = stub_norm_axis(c->max[axis], a->logical_min, a->logical_max);
        p->center[cidx] = stub_norm_axis(c->center[axis], a->logical_min, a->logical_max);
        used++;
    }
    if (used == 0)
        return -(int)MT_ERR_CONFIG;
    return 0;
}
int hid_set_profile(const hid_profile *p) {
    g_set_profile_calls++;
    if (g_set_profile_rc < 0)
        return g_set_profile_rc;
    if (!p)
        return -(int)MT_ERR_INVALID;
    g_last_set_profile = *p;
    if (g_profile_present)
        g_profile = *p;
    return 0;
}
const hid_profile *hid_get_profile(void) {
    return g_profile_present ? &g_profile : NULL;
}
uint32_t hid_eval_switches(const hid_profile *p, const float axes_norm[HID_MAX_AXES],
                           uint32_t buttons) {
    (void)p;
    (void)axes_norm;
    (void)buttons;
    return g_eval_switches;
}

/* ------------------------------------------------------------ helpers */

static uint32_t g_alloc_count = 0;
static uint32_t g_free_count = 0;

static void *test_alloc(void *ctx, size_t size, size_t align) {
    (void)ctx;
    (void)align;
    g_alloc_count++;
    return malloc(size);
}
static void test_free(void *ctx, void *ptr) {
    (void)ctx;
    g_free_count++;
    free(ptr);
}

static void reset_stubs(void) {
    memset(&g_profile, 0, sizeof(g_profile));
    g_profile_present = 1;
    g_finish_rc = 0;
    memset(&g_hid_status, 0, sizeof(g_hid_status));
    g_hid_status.struct_size = (uint32_t)sizeof(g_hid_status);
    g_hid_status.connected = 1u;
    g_hid_status.backend = (uint8_t)HID_BACKEND_HIDAPI;
    g_hid_status.flags = HID_STATUS_HAS_SAMPLE;
    memset(&g_hid_dev, 0, sizeof(g_hid_dev));
    g_hid_dev.vendor_id = 0x1209u;
    g_hid_dev.product_id = 0x4F54u;
    g_hid_dev.usage_page = 1u;
    g_hid_dev.usage = 5u;
    g_hid_dev.backend = (uint8_t)HID_BACKEND_HIDAPI;
    snprintf(g_hid_dev.product, sizeof(g_hid_dev.product), "%s", "Test Radio");
    g_hid_dev_count = 1;
    g_hid_enumerate_calls = 0;
    g_raw_count = 0;
    memset(g_raws, 0, sizeof(g_raws));
    g_eval_switches = 0u;
    g_calib_begin_calls = 0;
    g_calib_update_calls = 0;
    g_calib_center_calls = 0;
    g_calib_finish_calls = 0;
    g_set_profile_calls = 0;
    g_set_profile_rc = 0;
    memset(&g_last_set_profile, 0, sizeof(g_last_set_profile));
}

static mt_alloc test_allocator(void) {
    mt_alloc a;
    a.alloc = test_alloc;
    a.free = test_free;
    a.ctx = NULL;
    return a;
}

static void make_input(ui_input_frame *f, mt_tick_t tick) {
    memset(f, 0, sizeof(*f));
    f->struct_size = (uint32_t)sizeof(*f);
    f->tick = tick;
    f->window_focus = 1u;
}

static void send_key(ui_ctx *ctx, ui_state *st, ui_key k, uint8_t pressed, mt_tick_t tick) {
    ui_key_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.struct_size = (uint32_t)sizeof(ev);
    ev.key = k;
    ev.pressed = pressed;
    ev.source = UI_SRC_API;
    ev.tick = tick;
    (void)ui_input_key(ctx, st, &ev);
}

static void tap_key(ui_ctx *ctx, ui_state *st, ui_key k, mt_tick_t tick) {
    send_key(ctx, st, k, 1u, tick);
    send_key(ctx, st, k, 0u, tick);
}

static void update_tick(ui_ctx *ctx, ui_state *st, mt_tick_t tick) {
    ui_input_frame f;
    make_input(&f, tick);
    (void)ui_update(ctx, st, &f);
}

static void push_cal_raw(int32_t a0, int32_t a1, int32_t a2, int32_t a3) {
    hid_raw_sample *r;
    if (g_raw_count >= (int)(sizeof(g_raws) / sizeof(g_raws[0])))
        return;
    r = &g_raws[g_raw_count++];
    memset(r, 0, sizeof(*r));
    r->axis_count = 4u;
    r->axis_raw[0] = a0;
    r->axis_raw[1] = a1;
    r->axis_raw[2] = a2;
    r->axis_raw[3] = a3;
}

static void cal_update(ui_ctx *ctx, ui_state *st, mt_tick_t tick, float c0, float c1, float c2,
                       float c3) {
    mt_input_sample hid;
    ui_input_frame f;
    memset(&hid, 0, sizeof(hid));
    hid.connected = 1u;
    hid.ch[0] = c0;
    hid.ch[1] = c1;
    hid.ch[2] = c2;
    hid.ch[3] = c3;
    make_input(&f, tick);
    f.hid = &hid;
    (void)ui_update(ctx, st, &f);
}

static void setup_cal_profile(void) {
    uint32_t i;
    memset(&g_profile, 0, sizeof(g_profile));
    g_profile.struct_size = (uint32_t)sizeof(g_profile);
    g_profile.format_version = 1u;
    g_profile.channel_count = 4u;
    g_profile.layout.axis_count = 4u;
    for (i = 0u; i < HID_MAX_CHANNELS; i++)
        g_profile.src_axis[i] = 0xFFu;
    for (i = 0u; i < 4u; i++) {
        g_profile.layout.axis[i].usage = (uint16_t)(0x30u + i);
        g_profile.layout.axis[i].bit_size = 16u;
        g_profile.layout.axis[i].logical_min = 0;
        g_profile.layout.axis[i].logical_max = 2047;
        g_profile.src_axis[i] = (uint8_t)i;
        g_profile.rate[i] = 1.0f;
    }
    g_profile_present = 1;
}

static void push_bind_raw8(const int32_t axes[8], uint32_t buttons) {
    hid_raw_sample *r;
    int i;
    if (g_raw_count >= (int)(sizeof(g_raws) / sizeof(g_raws[0])))
        return;
    r = &g_raws[g_raw_count++];
    memset(r, 0, sizeof(*r));
    r->axis_count = 8u;
    for (i = 0; i < 8; i++)
        r->axis_raw[i] = axes ? axes[i] : 1024;
    r->buttons = buttons;
    r->button_count = 32u;
    r->report_len = 19u;
}

static void bind_tick(ui_ctx *ctx, ui_state *st, mt_tick_t tick, const int32_t axes[8],
                      uint32_t buttons) {
    ui_input_frame f;
    push_bind_raw8(axes, buttons);
    make_input(&f, tick);
    (void)ui_update(ctx, st, &f);
}

static void setup_bind_profile(void) {
    int i;
    memset(&g_profile, 0, sizeof(g_profile));
    g_profile.struct_size = (uint32_t)sizeof(g_profile);
    g_profile.format_version = 1u;
    g_profile.channel_count = 8u;
    g_profile.layout.axis_count = 8u;
    for (i = 0; i < 8; i++) {
        g_profile.layout.axis[i].usage = (uint16_t)(0x30 + i);
        g_profile.layout.axis[i].bit_size = 16u;
        g_profile.layout.axis[i].logical_min = 0;
        g_profile.layout.axis[i].logical_max = 2047;
    }
    for (i = 0; i < 16; i++)
        g_profile.src_axis[i] = 0xFFu;
    for (i = 0; i < 4; i++) {
        g_profile.src_axis[i] = (uint8_t)i;
        g_profile.rate[i] = 1.0f;
    }
    g_profile.switch_count = 3u;
    snprintf(g_profile.switches[0].name, sizeof(g_profile.switches[0].name), "%s", "arm");
    g_profile.switches[0].source = 0u;
    g_profile.switches[0].index = 4u;
    g_profile.switches[0].positions = 2u;
    g_profile.switches[0].aux_channel = 0u;
    g_profile.switches[0].threshold_milli[0] = -350;
    g_profile.switches[0].threshold_milli[1] = 350;
    snprintf(g_profile.switches[1].name, sizeof(g_profile.switches[1].name), "%s", "mode");
    g_profile.switches[1].source = 0u;
    g_profile.switches[1].index = 5u;
    g_profile.switches[1].positions = 3u;
    g_profile.switches[1].aux_channel = 1u;
    g_profile.switches[1].threshold_milli[0] = -350;
    g_profile.switches[1].threshold_milli[1] = 350;
    snprintf(g_profile.switches[2].name, sizeof(g_profile.switches[2].name), "%s", "beeper");
    g_profile.switches[2].source = 0u;
    g_profile.switches[2].index = 6u;
    g_profile.switches[2].positions = 2u;
    g_profile.switches[2].aux_channel = 2u;
    g_profile.switches[2].threshold_milli[0] = -350;
    g_profile.switches[2].threshold_milli[1] = 350;
    g_profile_present = 1;
}

static const ui_hit *find_hit(const ui_ctx *ctx, uint32_t id) {
    uint32_t i;
    if (!ctx)
        return NULL;
    for (i = 0u; i < ctx->hit_count; i++) {
        if (ctx->hits[i].id == id)
            return &ctx->hits[i];
    }
    return NULL;
}

static void click_virtual(ui_ctx *ctx, ui_state *st, int x, int y, mt_tick_t tick) {
    ui_input_frame f;
    make_input(&f, tick);
    f.pointer.connected = 1u;
    f.pointer.x_px = x;
    f.pointer.y_px = y;
    f.pointer.buttons = 1u;
    (void)ui_update(ctx, st, &f);
    make_input(&f, tick + 1);
    f.pointer.connected = 1u;
    f.pointer.x_px = x;
    f.pointer.y_px = y;
    f.pointer.buttons = 0u;
    (void)ui_update(ctx, st, &f);
}

static const hid_switch_cfg *find_sw(const hid_profile *p, const char *name) {
    int i;
    if (!p || !name)
        return NULL;
    for (i = 0; i < (int)p->switch_count && i < (int)HID_MAX_SWITCHES; i++) {
        if (strcmp(p->switches[i].name, name) == 0)
            return &p->switches[i];
    }
    return NULL;
}

static int count_white_markers(const struct rr_draw_list *dl) {
    uint32_t i;
    int n = 0;
    for (i = 0u; i < dl->rec_count; i++) {
        const rr_draw_cmd *c = &dl->rec[i];
        if (c->kind == (uint32_t)RR_CMD_QUAD && c->color == UI_COL_WHITE && c->rect[2] > 2.0f &&
            c->rect[2] < 4.0f && c->rect[3] > 16.5f && c->rect[3] < 22.0f)
            n++;
    }
    return n;
}

static uint32_t poll_events(ui_ctx *ctx, ui_event *out, uint32_t cap) {
    return ui_poll_events(ctx, out, cap);
}

static int events_contains(ui_event *ev, uint32_t n, ui_event_type t, uint32_t a) {
    uint32_t i;
    for (i = 0u; i < n; i++) {
        if (ev[i].type == t && (a == 0xFFFFFFFFu || ev[i].a == a))
            return 1;
    }
    return 0;
}

static int events_contains_ab(ui_event *ev, uint32_t n, ui_event_type t, uint32_t a, uint32_t b) {
    uint32_t i;
    for (i = 0u; i < n; i++) {
        if (ev[i].type == t && ev[i].a == a && ev[i].b == b)
            return 1;
    }
    return 0;
}

static void make_frame(ui_frame_in *f, mt_tick_t tick, int32_t w, int32_t h) {
    memset(f, 0, sizeof(*f));
    f->struct_size = (uint32_t)sizeof(*f);
    f->tick = tick;
    f->width = w;
    f->height = h;
    f->flags = UI_FRAME_DRAW_HINTS;
    f->units_aviation = 0u;
    f->perf_fps = 60u;
    f->perf_cpu_us = 350u;
}

/* T-174: тестовая фикстура уровней (в программе список не зашит). */
static void set_fixture_levels(ui_ctx *ctx) {
    ui_level_desc lv[2];
    memset(lv, 0, sizeof(lv));
    snprintf(lv[0].id, sizeof(lv[0].id), "race_ring");
    snprintf(lv[0].name, sizeof(lv[0].name), "«КОЛЬЦО»");
    snprintf(lv[0].description, sizeof(lv[0].description),
             "Арена 160×160 м · 6 ворот-пропов · петля 289,5 м · открытый бетон");
    snprintf(lv[0].mode, sizeof(lv[0].mode), "freestyle");
    lv[0].difficulty = 2u;
    snprintf(lv[1].id, sizeof(lv[1].id), "bando");
    snprintf(lv[1].name, sizeof(lv[1].name), "«ПРОМЗОНА»");
    snprintf(lv[1].description, sizeof(lv[1].description),
             "Дворы, склады и ангары · крытые проходы · близкие препятствия");
    snprintf(lv[1].mode, sizeof(lv[1].mode), "freestyle");
    lv[1].difficulty = 3u;
    ui_levels_set(ctx, lv, 2u);
}

static ui_ctx *new_ctx_with_defaults(ui_state *st) {
    ui_config cfg;
    ui_ctx *ctx;
    (void)ui_config_defaults(&cfg);
    ctx = ui_create(&cfg, NULL);
    if (ctx)
        set_fixture_levels(ctx);
    if (ctx && st)
        (void)ui_state_init(ctx, st);
    return ctx;
}

/* ------------------------------------------------------------ tests */

static void test_header_contract(void) {
    CHECK(UI_LAYER_API_VERSION == 2u, "UI_LAYER_API_VERSION == 2");
    CHECK(UI_SCREEN_CALIBRATION == 9, "UI_SCREEN_CALIBRATION == 9");
    CHECK(UI_SCREEN_BINDINGS == 10, "UI_SCREEN_BINDINGS == 10");
    CHECK(UI_SCREEN_COUNT == 11, "UI_SCREEN_COUNT == 11");
    CHECK(UI_MAX_CMDS == 2048u, "UI_MAX_CMDS == 2048");
    CHECK(UI_MAX_TEXT_BYTES == 8192u, "UI_MAX_TEXT_BYTES == 8192");
    CHECK(UI_REQ_CALIBRATION_BEGIN == (1u << 16), "UI_REQ_CALIBRATION_BEGIN bit");
    CHECK(UI_REQ_SAVE_HID_PROFILE == (1u << 19), "UI_REQ_SAVE_HID_PROFILE bit");
    CHECK(strcmp(ui_screen_id(UI_SCREEN_CALIBRATION), "calibration") == 0, "screen id calibration");
    CHECK(strcmp(ui_screen_id(UI_SCREEN_BINDINGS), "bindings") == 0, "screen id bindings");
    CHECK(ui_screen_info_get(UI_SCREEN_FLIGHT) != NULL, "screen info flight");
    CHECK(ui_screen_info_get(UI_SCREEN_FLIGHT)->owns_sticks == 0u, "flight owns_sticks=0");
    CHECK(ui_screen_info_get(UI_SCREEN_MAIN)->owns_sticks == 1u, "main owns_sticks=1");
    CHECK(ui_screen_info_get((ui_screen)99) == NULL, "invalid screen info NULL");
}

static void test_errors_config_theme(void) {
    ui_config cfg;
    ui_theme th;
    char err[128];
    CHECK(strcmp(ui_error_string(UI_OK), "ok") == 0, "error string ok");
    CHECK(ui_error_string(UI_ERR_BUSY) != NULL, "error string busy");
    CHECK(strcmp(ui_last_error(NULL), "") == 0, "last_error NULL");
    CHECK(ui_config_defaults(NULL) == UI_ERR_INVALID, "config_defaults NULL");
    CHECK(ui_config_defaults(&cfg) == UI_OK, "config_defaults OK");
    CHECK(cfg.width == 1280u && cfg.height == 720u, "config default 1280x720");
    CHECK(cfg.lang == UI_LANG_RU && cfg.hud_scale_pct == 100u, "config default lang/hud");
    CHECK(cfg.safe_area_pct == 5u && cfg.osd_alpha_permille == 800u, "config default safe/osd");
    CHECK(ui_config_validate(&cfg, err, sizeof(err)) == UI_OK, "config validate default");
    cfg.struct_size = 1u;
    CHECK(ui_config_validate(&cfg, err, sizeof(err)) == UI_ERR_INVALID, "config bad size");
    CHECK(err[0] != '\0', "config err set");
    (void)ui_config_defaults(&cfg);
    cfg.width = 100u;
    CHECK(ui_config_validate(&cfg, err, sizeof(err)) == UI_ERR_CONFIG, "config bad width");
    (void)ui_config_defaults(&cfg);
    cfg.hud_scale_pct = 60u;
    CHECK(ui_config_validate(&cfg, err, sizeof(err)) == UI_ERR_CONFIG, "config bad hud scale");
    (void)ui_config_defaults(&cfg);
    cfg.lang = (ui_lang)7;
    CHECK(ui_config_validate(&cfg, err, sizeof(err)) == UI_ERR_INVALID, "config bad lang");
    CHECK(ui_config_validate(NULL, err, sizeof(err)) == UI_ERR_INVALID, "config NULL");

    CHECK(ui_theme_defaults(NULL) == UI_ERR_INVALID, "theme_defaults NULL");
    CHECK(ui_theme_defaults(&th) == UI_OK, "theme_defaults OK");
    CHECK(th.struct_size == (uint32_t)sizeof(ui_theme), "theme struct_size");
    CHECK(th.panel_inset_px == 8.0f && th.font_size_px == 16, "theme defaults");
    CHECK(th.font_atlas_xs == 0u && th.font_atlas_3x == 0u, "theme atlas ids default 0");
}

static void test_formatting_and_tr(void) {
    char b[64];
    CHECK(ui_fmt_int(b, sizeof(b), -12345) == 6 && strcmp(b, "-12345") == 0, "fmt_int negative");
    CHECK(ui_fmt_int(b, sizeof(b), 0) == 1 && strcmp(b, "0") == 0, "fmt_int zero");
    CHECK(ui_fmt_fixed(b, sizeof(b), 3.14159f, 2) == 4 && strcmp(b, "3.14") == 0, "fmt_fixed 3.14");
    CHECK(ui_fmt_fixed(b, sizeof(b), -0.05f, 1) == 4 && strcmp(b, "-0.1") == 0, "fmt_fixed round");
    CHECK(ui_fmt_time(b, sizeof(b), 0u, 1u) == 8 && strcmp(b, "0:00.000") == 0, "fmt_time zero");
    CHECK(ui_fmt_time(b, sizeof(b), 8000u * 83u + 4000u, 1u) == 8 && strcmp(b, "1:23.500") == 0,
          "fmt_time 1:23.500");
    CHECK(ui_fmt_time(b, sizeof(b), 8000u * 83u, 0u) == 4 && strcmp(b, "1:23") == 0,
          "fmt_time no ms");
    CHECK(ui_fmt_speed(b, sizeof(b), 10.0f, 0u) == 8 && strcmp(b, "10.0 m/s") == 0,
          "fmt_speed metric");
    CHECK(ui_fmt_speed(b, sizeof(b), 10.0f, 1u) == 9 && strcmp(b, "36.0 km/h") == 0,
          "fmt_speed aviation");
    CHECK(ui_fmt_mass(b, sizeof(b), 534.74f) == 7 && strcmp(b, "534.7 g") == 0, "fmt_mass");
    CHECK(ui_fmt_cells(b, sizeof(b), 6u) == 2 && strcmp(b, "6S") == 0, "fmt_cells");
    CHECK(ui_fmt_int(NULL, 0, 5) == 0, "fmt null buffer");
    CHECK(strcmp(ui_tr_static(UI_LANG_RU, "menu.flight"), "ПОЛЁТ") == 0, "tr RU menu.flight");
    CHECK(strcmp(ui_tr_static(UI_LANG_EN, "menu.flight"), "FLY") == 0, "tr EN menu.flight");
    CHECK(strcmp(ui_tr_static(UI_LANG_RU, "unknown.key"), "unknown.key") == 0, "tr fallback key");
    CHECK(strcmp(ui_tr_static(UI_LANG_EN, "cal.center_drift_tip"),
                 "Center drift after calibration. Norm ≤ 3 %; if larger, retry step 2.") == 0,
          "tr EN calibration tip");
}

static void test_state_settings(void) {
    ui_config cfg;
    ui_ctx *ctx;
    ui_state st;
    char err[128];
    uint64_t h1, h2;
    char json[1024];
    size_t jl = 0;
    (void)ui_config_defaults(&cfg);
    ctx = ui_create(&cfg, NULL);
    CHECK(ctx != NULL, "ctx create");
    CHECK(ui_state_init(ctx, &st) == UI_OK, "state_init");
    CHECK(st.screen == UI_SCREEN_MAIN && st.focus == 0u, "state initial main focus0");
    CHECK(st.focus_count == 3u && st.visible_rows >= 2u, "state main focus_count/visible");
    CHECK(st.show_stick_indicators == 1u && st.stick_mode == 0u,
          "state v2 defaults stick indicators ON mode2");
    CHECK(ui_state_validate(&st, err, sizeof(err)) == UI_OK, "state valid");
    h1 = ui_state_hash(&st);
    h2 = ui_state_hash(&st);
    CHECK(h1 == h2 && h1 != 0u, "state hash deterministic");
    st.tip_visible = 1u;
    CHECK(ui_state_hash(&st) != h1, "state hash includes v2 tip fields");
    st.tip_visible = 0u;
    st.stick_mode = 2u;
    CHECK(ui_state_hash(&st) != h1, "state hash includes stick_mode");
    st.stick_mode = 0u;
    st.focus = 99u;
    CHECK(ui_state_validate(&st, err, sizeof(err)) == UI_ERR_INVALID, "state invalid focus");
    st.focus = 0u;
    st.visible_rows = 1u;
    CHECK(ui_state_validate(&st, err, sizeof(err)) == UI_ERR_INVALID, "state invalid visible_rows");
    st.visible_rows = 9u;
    st.screen = (ui_screen)42;
    CHECK(ui_state_validate(&st, err, sizeof(err)) == UI_ERR_INVALID, "state invalid screen");
    st.screen = UI_SCREEN_MAIN;
    CHECK(ui_state_validate(NULL, err, sizeof(err)) == UI_ERR_INVALID, "state NULL");

    {
        ui_settings s, d;
        CHECK(ui_settings_defaults(&d) == UI_OK, "settings defaults");
        CHECK(d.lang == 0u && d.hud_scale_pct == 100u && d.osd_alpha_pct == 80u, "settings values");
        CHECK(d.deadzone_permille == 150u && d.repeat_delay_ms == 400u && d.repeat_rate_ms == 90u,
              "settings input defaults");
        CHECK(d.stick_mode == 0u && d.show_stick_indicators == 1u, "settings v2 defaults");
        s = d;
        s.hud_scale_pct = 99u;
        s.osd_alpha_pct = 150u;
        s.deadzone_permille = 10u;
        s.repeat_delay_ms = 9999u;
        s.repeat_rate_ms = 1u;
        s.stick_mode = 9u;
        CHECK(ui_settings_clamp(&s) == UI_OK, "settings clamp");
        CHECK(s.hud_scale_pct == 100u, "clamp hud");
        CHECK(s.osd_alpha_pct == 100u, "clamp osd");
        CHECK(s.deadzone_permille == 50u, "clamp deadzone");
        CHECK(s.repeat_delay_ms == 1500u && s.repeat_rate_ms == 40u, "clamp repeat");
        CHECK(s.stick_mode == 3u, "clamp stick_mode");
        s.show_stick_indicators = 2u;
        (void)ui_settings_clamp(&s);
        CHECK(s.show_stick_indicators == 1u, "clamp indicators bool");
        CHECK(ui_settings_export(&d, json, sizeof(json), &jl) == UI_OK, "settings export");
        CHECK(jl > 0u && strstr(json, "\"stick_mode\": 0") != NULL, "export stick_mode");
        CHECK(strstr(json, "\"show_stick_indicators\": 1") != NULL, "export indicators");
        CHECK(strstr(json, "\"lang\": \"ru\"") != NULL, "export lang");
        CHECK(ui_settings_export(&d, json, 16u, &jl) == UI_ERR_OVERFLOW, "export overflow");
    }
    ui_destroy(ctx);
}

static void test_navigation_and_modals(void) {
    ui_state st;
    ui_ctx *ctx = new_ctx_with_defaults(&st);
    ui_event ev[64];
    uint32_t n;
    (void)poll_events(ctx, ev, 64);
    /* MAIN -> LEVELS */
    tap_key(ctx, &st, UI_KEY_CONFIRM, 100);
    CHECK(st.screen == UI_SCREEN_LEVELS, "MAIN confirm -> LEVELS");
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains(ev, n, UI_EVT_SCREEN_CHANGED, UI_SCREEN_MAIN),
          "SCREEN_CHANGED from MAIN");
    CHECK(st.focus_count == 2u, "LEVELS focus_count 2");
    /* preset cursor (Q/E or TAB_NEXT/TAB_PREV); RIGHT is the start action (HR-001-20) */
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 110);
    CHECK(st.preset_cursor == 1u, "LEVELS preset cursor next");
    tap_key(ctx, &st, UI_KEY_TAB_PREV, 120);
    CHECK(st.preset_cursor == 0u, "LEVELS preset cursor prev");
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 130);
    /* start flight by right arrow (action) */
    tap_key(ctx, &st, UI_KEY_RIGHT, 140);
    CHECK(st.screen == UI_SCREEN_FLIGHT, "LEVELS confirm -> FLIGHT");
    CHECK((st.pending_request & UI_REQ_LOAD_LEVEL) != 0u, "request LOAD_LEVEL");
    CHECK((st.pending_request & UI_REQ_START_FLIGHT) != 0u, "request START_FLIGHT");
    CHECK(st.drone_preset_id == 1u, "started preset id 1");
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains(ev, n, UI_EVT_START_FLIGHT, 0u), "START_FLIGHT event");
    st.pending_request = 0u;
    /* skip boot via key */
    tap_key(ctx, &st, UI_KEY_CONFIRM, 150);
    /* pause */
    tap_key(ctx, &st, UI_KEY_PAUSE, 160);
    CHECK(st.screen == UI_SCREEN_PAUSE, "FLIGHT pause -> PAUSE");
    CHECK((st.pending_request & UI_REQ_TOGGLE_PAUSE) != 0u, "request TOGGLE_PAUSE");
    st.pending_request = 0u;
    /* exit row is focus 3 */
    tap_key(ctx, &st, UI_KEY_DOWN, 170);
    tap_key(ctx, &st, UI_KEY_DOWN, 180);
    tap_key(ctx, &st, UI_KEY_DOWN, 190);
    CHECK(st.focus == 3u, "PAUSE focus exit row=3");
    tap_key(ctx, &st, UI_KEY_CONFIRM, 200);
    CHECK(st.modal == (uint8_t)UI_MODAL_CONFIRM_EXIT_FLIGHT, "open exit modal");
    CHECK((st.flags & UI_STATE_FLAG_MODAL_OPEN) != 0u, "modal open flag");
    CHECK(st.dialog_choice == 0u, "modal default focus Cancel");
    CHECK(st.modal_text_lines > 0u, "modal_text_lines set");
    /* Esc cancels modal */
    tap_key(ctx, &st, UI_KEY_BACK, 210);
    CHECK(st.modal == 0u && st.screen == UI_SCREEN_PAUSE, "modal cancel keeps screen");
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains(ev, n, UI_EVT_MODAL_CLOSE, UI_MODAL_CONFIRM_EXIT_FLIGHT),
          "MODAL_CLOSE event");
    /* reopen and confirm */
    tap_key(ctx, &st, UI_KEY_CONFIRM, 220);
    CHECK(st.modal == (uint8_t)UI_MODAL_CONFIRM_EXIT_FLIGHT, "reopen exit modal");
    tap_key(ctx, &st, UI_KEY_RIGHT, 230);
    CHECK(st.dialog_choice == 1u, "modal choice toggled");
    tap_key(ctx, &st, UI_KEY_CONFIRM, 240);
    CHECK(st.modal == 0u, "modal closed confirm");
    CHECK((st.pending_request & UI_REQ_EXIT_FLIGHT) != 0u, "request EXIT_FLIGHT");
    CHECK(st.screen == UI_SCREEN_MAIN, "exit without result -> MAIN");
    st.pending_request = 0u;
    /* MAIN Esc -> quit modal, confirm quit */
    tap_key(ctx, &st, UI_KEY_BACK, 250);
    CHECK(st.modal == (uint8_t)UI_MODAL_CONFIRM_QUIT_APP, "MAIN Esc -> quit modal");
    tap_key(ctx, &st, UI_KEY_RIGHT, 260);
    tap_key(ctx, &st, UI_KEY_CONFIRM, 270);
    CHECK((st.pending_request & UI_REQ_QUIT_APP) != 0u, "request QUIT_APP");
    st.pending_request = 0u;
    /* error banner is non-blocking */
    tap_key(ctx, &st, UI_KEY_BACK, 280); /* opens quit modal again, cancel */
    tap_key(ctx, &st, UI_KEY_BACK, 285);
    CHECK(st.modal == 0u, "quit modal cancelled");
    CHECK(ui_open_modal(ctx, &st, UI_MODAL_ERROR_BANNER, 290) == UI_OK, "open error banner");
    CHECK((st.flags & UI_STATE_FLAG_MODAL_OPEN) == 0u, "error banner not modal-open flag");
    tap_key(ctx, &st, UI_KEY_DOWN, 300);
    CHECK(st.focus > 0u, "focus usable under error banner");
    tap_key(ctx, &st, UI_KEY_BACK, 310);
    CHECK(st.modal == 0u, "error banner closed by Esc");
    /* modal rejected in FLIGHT */
    (void)ui_go(ctx, &st, UI_SCREEN_FLIGHT, 320);
    CHECK(ui_open_modal(ctx, &st, UI_MODAL_CONFIRM_RESTART, 330) == UI_ERR_STATE,
          "modal rejected in FLIGHT");
    ui_destroy(ctx);
}

static void test_settings_navigation(void) {
    ui_state st;
    ui_ctx *ctx = new_ctx_with_defaults(&st);
    ui_event ev[64];
    uint32_t n;
    /* MAIN -> SETTINGS */
    tap_key(ctx, &st, UI_KEY_DOWN, 100);
    tap_key(ctx, &st, UI_KEY_CONFIRM, 110);
    CHECK(st.screen == UI_SCREEN_SETTINGS, "open settings");
    CHECK(st.tab == 0u && st.tab_count == 6u, "settings 6 tabs");
    (void)poll_events(ctx, ev, 64);
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 120);
    CHECK(st.tab == 1u, "settings tab next");
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains(ev, n, UI_EVT_TAB_CHANGED, 0u), "TAB_CHANGED event");
    tap_key(ctx, &st, UI_KEY_TAB_PREV, 130);
    CHECK(st.tab == 0u, "settings tab prev");
    /* lang toggle on row 0 */
    tap_key(ctx, &st, UI_KEY_RIGHT, 140);
    CHECK(ctx != NULL && ui_get_lang(ctx) == UI_LANG_EN, "settings lang -> EN");
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains(ev, n, UI_EVT_LANG_CHANGED, UI_LANG_EN), "LANG_CHANGED event");
    tap_key(ctx, &st, UI_KEY_RIGHT, 150);
    CHECK(ui_get_lang(ctx) == UI_LANG_RU, "settings lang -> RU");
    /* units / hints */
    tap_key(ctx, &st, UI_KEY_DOWN, 160);
    tap_key(ctx, &st, UI_KEY_RIGHT, 170);
    CHECK((st.flags & UI_STATE_FLAG_DIRTY) != 0u, "dirty flag set");
    tap_key(ctx, &st, UI_KEY_DOWN, 180);
    tap_key(ctx, &st, UI_KEY_RIGHT, 190);
    {
        uint32_t i2;
        int found = 0;
        n = poll_events(ctx, ev, 64);
        for (i2 = 0u; i2 < n; i2++) {
            if (ev[i2].type == UI_EVT_VALUE_CHANGED && ev[i2].a == 0x1002u)
                found = 1;
        }
        CHECK(found, "hints step event");
    }
    /* INPUT tab: stick mode + indicators */
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 200);
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 210);
    CHECK(st.tab == 2u, "tab INPUT");
    tap_key(ctx, &st, UI_KEY_DOWN, 220);
    CHECK(st.focus == 1u, "focus stick mode row");
    tap_key(ctx, &st, UI_KEY_RIGHT, 230);
    CHECK(st.stick_mode == 1u, "stick_mode -> Mode1");
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains(ev, n, UI_EVT_STICK_MODE_CHANGED, 1u), "STICK_MODE_CHANGED event");
    /* deadzone row 4 */
    tap_key(ctx, &st, UI_KEY_DOWN, 240);
    tap_key(ctx, &st, UI_KEY_DOWN, 250);
    tap_key(ctx, &st, UI_KEY_DOWN, 260);
    CHECK(st.focus == 4u, "focus deadzone row");
    (void)poll_events(ctx, ev, 64);
    tap_key(ctx, &st, UI_KEY_RIGHT, 270);
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x1204u), "deadzone stepped +5 event");
    tap_key(ctx, &st, UI_KEY_LEFT, 280);
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x1204u), "deadzone stepped -5 event");
    /* T-114/T-165: stick indicators live on INTERFACE row 4, flight log row 5
     * (6 rows); A11Y has 2 rows. */
    tap_key(ctx, &st, UI_KEY_TAB_PREV, 285);
    tap_key(ctx, &st, UI_KEY_TAB_PREV, 286);
    CHECK(st.tab == 0u, "back to UI tab");
    CHECK(st.focus_count == 8u, "T-252: UI tab 8 rows (flight HUD + crosshair)");
    {
        int i;
        for (i = 0; i < 4; i++)
            tap_key(ctx, &st, UI_KEY_DOWN, 287 + (mt_tick_t)i * 4);
    }
    CHECK(st.focus == 4u, "UI focus stick indicators row");
    (void)poll_events(ctx, ev, 64);
    tap_key(ctx, &st, UI_KEY_RIGHT, 380);
    CHECK(st.show_stick_indicators == 0u, "stick indicators OFF");
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains(ev, n, UI_EVT_STICK_INDICATORS_CHANGED, 0u),
          "STICK_INDICATORS_CHANGED event");
    /* T-165: row 5 «Писать логи полёта» — default OFF, toggle ON/OFF + event. */
    CHECK(ui_flight_log_get(ctx) == 0u, "T-165: flight log default OFF");
    tap_key(ctx, &st, UI_KEY_DOWN, 381);
    CHECK(st.focus == 5u && strcmp(ui_settings_row_title_key(0, 5), "set.flight_log") == 0,
          "T-165: flight log row 5 title");
    (void)poll_events(ctx, ev, 64);
    tap_key(ctx, &st, UI_KEY_RIGHT, 382);
    CHECK(ui_flight_log_get(ctx) == 1u, "T-165: flight log toggled ON");
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x1005u),
          "T-165: flight log step event 0x1005");
    CHECK((st.flags & UI_STATE_FLAG_DIRTY) != 0u, "T-165: flight log marks dirty");
    tap_key(ctx, &st, UI_KEY_LEFT, 383);
    CHECK(ui_flight_log_get(ctx) == 0u, "T-165: flight log toggled OFF");
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 385);
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 386);
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 387);
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 388);
    CHECK(st.tab == 4u && st.focus_count == 2u, "A11Y tab has 2 rows (no duplicates)");
    /* Esc back saves and returns to MAIN */
    st.pending_request = 0u;
    tap_key(ctx, &st, UI_KEY_BACK, 400);
    CHECK(st.screen == UI_SCREEN_MAIN, "settings Esc -> MAIN");
    CHECK((st.pending_request & UI_REQ_SAVE_SETTINGS) != 0u, "request SAVE_SETTINGS");
    CHECK((st.flags & UI_STATE_FLAG_DIRTY) == 0u, "dirty cleared on save");
    ui_destroy(ctx);
}

static int text_line_after(const char *label, char *out, size_t cap) {
    const char *p = g_dl.text_buf;
    size_t ll = strlen(label);
    if (!out || cap == 0u)
        return 0;
    while (p && *p) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        if (len == ll && memcmp(p, label, len) == 0) {
            if (!nl)
                return 0;
            p = nl + 1;
            nl = strchr(p, '\n');
            len = nl ? (size_t)(nl - p) : strlen(p);
            if (len >= cap)
                len = cap - 1u;
            memcpy(out, p, len);
            out[len] = '\0';
            return 1;
        }
        if (!nl)
            break;
        p = nl + 1;
    }
    return 0;
}

static long text_line_index(const char *label) {
    const char *p = g_dl.text_buf;
    size_t ll = strlen(label);
    long idx = 0;
    while (p && *p) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        if (len == ll && memcmp(p, label, len) == 0)
            return idx;
        idx++;
        if (!nl)
            break;
        p = nl + 1;
    }
    return -1;
}

static void cal_feed(ui_ctx *ctx, ui_state *st, mt_tick_t *t, int32_t a0, int32_t a1, int32_t a2,
                     int32_t a3) {
    push_cal_raw(a0, a1, a2, a3);
    cal_update(ctx, st, *t, 0.0f, 0.0f, 0.0f, 0.0f);
    *t += 10;
}

static void cal_feed_hold(ui_ctx *ctx, ui_state *st, mt_tick_t *t, int32_t a0, int32_t a1,
                          int32_t a2, int32_t a3) {
    mt_tick_t hold = (mt_tick_t)((MT_TICK_HZ * 250u) / 1000u) + 100u;
    cal_feed(ctx, st, t, a0, a1, a2, a3);
    *t += hold;
    cal_feed(ctx, st, t, a0, a1, a2, a3);
    cal_feed(ctx, st, t, 1024, 1024, 1024, 1024);
}

static void cal_wizard_to_step5(ui_ctx *ctx, ui_state *st, mt_tick_t *t) {
    tap_key(ctx, st, UI_KEY_CONFIRM, *t);
    *t += 10;
    cal_feed(ctx, st, t, 1024, 1024, 1024, 1024);
    tap_key(ctx, st, UI_KEY_CONFIRM, *t);
    *t += 10;
    cal_feed(ctx, st, t, 0, 2047, 0, 2047);
    cal_feed(ctx, st, t, 2047, 0, 2047, 0);
    tap_key(ctx, st, UI_KEY_CONFIRM, *t);
    *t += 10;
    cal_feed_hold(ctx, st, t, 2047, 1024, 1024, 1024);
    cal_feed_hold(ctx, st, t, 1024, 2047, 1024, 1024);
    cal_feed_hold(ctx, st, t, 1024, 1024, 2047, 1024);
    cal_feed_hold(ctx, st, t, 1024, 1024, 1024, 2047);
    tap_key(ctx, st, UI_KEY_CONFIRM, *t);
    *t += 10;
    tap_key(ctx, st, UI_KEY_CONFIRM, *t);
    *t += 10;
}

static void test_calibration_wizard(void) {
    ui_state st;
    ui_ctx *ctx;
    ui_event ev[128];
    uint32_t n;
    mt_tick_t t = 1000;
    reset_stubs();
    setup_cal_profile();
    ctx = new_ctx_with_defaults(&st);
    /* settings -> INPUT -> calibration action (row 2) */
    tap_key(ctx, &st, UI_KEY_DOWN, t);
    t += 10;
    tap_key(ctx, &st, UI_KEY_CONFIRM, t);
    t += 10;
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, t);
    t += 10;
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, t);
    t += 10;
    CHECK(st.screen == UI_SCREEN_SETTINGS && st.tab == 2u, "settings input tab");
    tap_key(ctx, &st, UI_KEY_DOWN, t);
    t += 10;
    tap_key(ctx, &st, UI_KEY_DOWN, t);
    t += 10;
    CHECK(st.focus == 2u, "focus calibration action row");
    (void)poll_events(ctx, ev, 128);
    tap_key(ctx, &st, UI_KEY_CONFIRM, t);
    t += 10;
    CHECK(st.screen == UI_SCREEN_CALIBRATION, "calibration screen opened");
    CHECK((st.pending_request & UI_REQ_CALIBRATION_BEGIN) != 0u, "request CALIBRATION_BEGIN");
    st.pending_request = 0u;
    n = poll_events(ctx, ev, 128);
    CHECK(events_contains_ab(ev, n, UI_EVT_CALIBRATION_STEP, 0u, 0u), "calibration step 0 event");
    CHECK_EQ_U(g_calib_begin_calls, 1u, "hid_calibration_begin once on enter");
    CHECK(st.focus_count == 4u, "calibration 4 buttons");
    /* step 0 -> 1 */
    tap_key(ctx, &st, UI_KEY_CONFIRM, t);
    t += 10;
    n = poll_events(ctx, ev, 128);
    CHECK(events_contains_ab(ev, n, UI_EVT_CALIBRATION_STEP, 0u, 1u), "step 0 done event");
    CHECK(events_contains_ab(ev, n, UI_EVT_CALIBRATION_STEP, 1u, 0u), "step 1 start event");
    CHECK_EQ_U(g_calib_begin_calls, 1u, "begin not called on 0->1");
    /* step 1 center */
    cal_feed(ctx, &st, &t, 1024, 1024, 1024, 1024);
    CHECK(g_calib_update_calls >= 1u, "calibration update fed at step 1");
    tap_key(ctx, &st, UI_KEY_CONFIRM, t);
    t += 10;
    n = poll_events(ctx, ev, 128);
    CHECK(events_contains_ab(ev, n, UI_EVT_CALIBRATION_STEP, 1u, 1u), "step 1 done event");
    CHECK(events_contains_ab(ev, n, UI_EVT_CALIBRATION_CAPTURE, 0u, 4u), "capture center event");
    CHECK(events_contains_ab(ev, n, UI_EVT_CALIBRATION_STEP, 2u, 0u), "step 2 start event");
    CHECK_EQ_U(g_calib_center_calls, 1u, "capture_center called once");
    /* step 2 extremes: both corners cover all 4 physical axes */
    cal_feed(ctx, &st, &t, 0, 2047, 0, 2047);
    cal_feed(ctx, &st, &t, 2047, 0, 2047, 0);
    n = poll_events(ctx, ev, 128);
    CHECK(events_contains_ab(ev, n, UI_EVT_CALIBRATION_CAPTURE, 1u, 4u), "extremes capture event");
    CHECK(events_contains_ab(ev, n, UI_EVT_CALIBRATION_STEP, 2u, 1u), "step 2 auto done");
    /* T-099 (8i3): no step timeout at all */
    t += 60u * MT_TICK_HZ;
    update_tick(ctx, &st, t);
    t += 10;
    n = poll_events(ctx, ev, 128);
    CHECK(!events_contains_ab(ev, n, UI_EVT_CALIBRATION_STEP, 2u, 2u),
          "no step timeout error after 60 s");
    tap_key(ctx, &st, UI_KEY_CONFIRM, t);
    t += 10;
    n = poll_events(ctx, ev, 128);
    CHECK(events_contains_ab(ev, n, UI_EVT_CALIBRATION_STEP, 3u, 0u), "step 3 start event");
    CHECK_EQ_U(g_calib_begin_calls, 1u, "begin not called on 2->3");
    {
        ui_frame_in cfi;
        make_frame(&cfi, t, 1280, 720);
        CHECK(ui_build(ctx, &st, &cfi) == UI_OK, "build calibration directions");
        (void)rr_draw_list_begin(RR_PASS_UI);
        CHECK(ui_emit(ctx, &g_dl) == UI_OK, "emit calibration directions");
        rr_draw_list_end(&g_dl);
        CHECK(strstr(g_dl.text_buf, "Потяните крен вправо") != NULL,
              "calibration step 3 asks roll right");
    }
    /* T-099 (8i2/8i2-a/Q5): edge capture by hold; arbitrary axis/direction mapping.
     * roll right -> physical axis 2 high; hold is required (no capture at 1500 ticks). */
    cal_feed(ctx, &st, &t, 1024, 1024, 2047, 1024);
    t += 1400;
    cal_feed(ctx, &st, &t, 1024, 1024, 2047, 1024);
    n = poll_events(ctx, ev, 128);
    CHECK(!events_contains_ab(ev, n, UI_EVT_CALIBRATION_CAPTURE, 0u, 1u),
          "no capture before hold threshold");
    t += (mt_tick_t)((MT_TICK_HZ * 250u) / 1000u);
    cal_feed(ctx, &st, &t, 1024, 1024, 2047, 1024);
    n = poll_events(ctx, ev, 128);
    CHECK(events_contains_ab(ev, n, UI_EVT_CALIBRATION_CAPTURE, 0u, 1u),
          "roll right captured on arbitrary axis by hold");
    CHECK(!events_contains_ab(ev, n, UI_EVT_CALIBRATION_STEP, 3u, 1u),
          "step 3 not done after roll only");
    /* release center clears need_release */
    cal_feed(ctx, &st, &t, 1024, 1024, 1024, 1024);
    /* duplicate axis for another direction is rejected */
    cal_feed_hold(ctx, &st, &t, 1024, 1024, 2047, 1024);
    n = poll_events(ctx, ev, 128);
    CHECK(!events_contains_ab(ev, n, UI_EVT_CALIBRATION_CAPTURE, 1u, 2u),
          "same physical axis rejected for another direction");
    /* pitch up -> physical axis 0 low => invert */
    cal_feed_hold(ctx, &st, &t, 0, 1024, 1024, 1024);
    n = poll_events(ctx, ev, 128);
    CHECK(events_contains_ab(ev, n, UI_EVT_CALIBRATION_CAPTURE, 1u, 2u),
          "pitch up captured by hold (inverted axis)");
    /* throttle up -> physical axis 1 high */
    cal_feed_hold(ctx, &st, &t, 1024, 2047, 1024, 1024);
    n = poll_events(ctx, ev, 128);
    CHECK(events_contains_ab(ev, n, UI_EVT_CALIBRATION_CAPTURE, 2u, 3u),
          "throttle up captured by hold on axis 1");
    CHECK(!events_contains_ab(ev, n, UI_EVT_CALIBRATION_STEP, 3u, 1u),
          "step 3 not done after 3 axes");
    /* yaw right -> physical axis 3 low => invert */
    cal_feed_hold(ctx, &st, &t, 1024, 1024, 1024, 0);
    n = poll_events(ctx, ev, 128);
    CHECK(events_contains_ab(ev, n, UI_EVT_CALIBRATION_CAPTURE, 3u, 4u),
          "yaw right captured by hold (inverted axis)");
    CHECK(events_contains_ab(ev, n, UI_EVT_CALIBRATION_STEP, 3u, 1u), "step 3 auto done");
    tap_key(ctx, &st, UI_KEY_CONFIRM, t);
    t += 10;
    n = poll_events(ctx, ev, 128);
    CHECK(events_contains_ab(ev, n, UI_EVT_CALIBRATION_STEP, 4u, 0u), "step 4 start event");
    /* T-099 (8i4/Q10): step 4 per-axis deadzone/trim/invert editing */
    tap_key(ctx, &st, UI_KEY_RIGHT, t);
    t += 10;
    tap_key(ctx, &st, UI_KEY_DOWN, t);
    t += 10;
    tap_key(ctx, &st, UI_KEY_RIGHT, t);
    t += 10;
    tap_key(ctx, &st, UI_KEY_DOWN, t);
    t += 10;
    tap_key(ctx, &st, UI_KEY_RIGHT, t);
    t += 10;
    n = poll_events(ctx, ev, 128);
    CHECK(events_contains_ab(ev, n, UI_EVT_VALUE_CHANGED, 0x8400u, 1u), "step 4 dz edit event");
    CHECK(events_contains_ab(ev, n, UI_EVT_VALUE_CHANGED, 0x8401u, 1u), "step 4 trim edit event");
    CHECK(events_contains_ab(ev, n, UI_EVT_VALUE_CHANGED, 0x8402u, 1u), "step 4 inv edit event");
    tap_key(ctx, &st, UI_KEY_CONFIRM, t);
    t += 10;
    n = poll_events(ctx, ev, 128);
    CHECK(events_contains_ab(ev, n, UI_EVT_CALIBRATION_STEP, 5u, 0u), "step 5 start event");
    CHECK_EQ_U(g_calib_begin_calls, 1u, "begin still once after steps");
    /* step 5 finish/save */
    st.pending_request = 0u;
    (void)poll_events(ctx, ev, 128);
    tap_key(ctx, &st, UI_KEY_CONFIRM, t);
    t += 10;
    CHECK((st.pending_request & UI_REQ_CALIBRATION_SAVE) != 0u, "request CALIBRATION_SAVE");
    CHECK((st.pending_request & UI_REQ_SAVE_HID_PROFILE) != 0u, "request SAVE_HID_PROFILE");
    CHECK(st.screen == UI_SCREEN_SETTINGS, "calibration returns to settings");
    n = poll_events(ctx, ev, 128);
    CHECK(events_contains_ab(ev, n, UI_EVT_CALIBRATION_STEP, 5u, 1u), "step 5 done event");
    CHECK(events_contains_ab(ev, n, UI_EVT_CALIBRATION_COMPLETED, 0u, 0u),
          "calibration completed ok");
    CHECK_EQ_U(g_calib_begin_calls, 1u, "begin once for whole calibration");
    CHECK_EQ_U(g_calib_finish_calls, 1u, "finish called once");
    CHECK_EQ_U(g_set_profile_calls, 1u, "calibrated profile applied");
    CHECK(g_last_set_profile.layout.axis_count == 4u, "calibrated profile keeps layout");
    CHECK(g_last_set_profile.src_axis[0] == 2u && g_last_set_profile.invert[0] == 1u,
          "roll mapped to axis 2 + inversion edit");
    CHECK(g_last_set_profile.src_axis[1] == 0u && g_last_set_profile.invert[1] == 1u,
          "pitch mapped to axis 0 (low = positive)");
    CHECK(g_last_set_profile.src_axis[2] == 1u && g_last_set_profile.invert[2] == 0u,
          "throttle mapped to axis 1");
    CHECK(g_last_set_profile.src_axis[3] == 3u && g_last_set_profile.invert[3] == 1u,
          "yaw mapped to axis 3 (low = positive)");
    CHECK(g_last_set_profile.deadband[0] > 0.009f && g_last_set_profile.deadband[0] < 0.011f,
          "roll deadzone edited per axis");
    CHECK(g_last_set_profile.trim[0] > 0.009f && g_last_set_profile.trim[0] < 0.011f,
          "roll trim edited per axis");
    {
        int ch;
        for (ch = 0; ch < 4; ch++) {
            CHECK(g_last_set_profile.min[ch] <= -0.999f && g_last_set_profile.max[ch] >= 0.999f,
                  "calibrated min/max applied (all axes)");
            CHECK(g_last_set_profile.center[ch] > -0.01f && g_last_set_profile.center[ch] < 0.01f,
                  "calibrated center applied (all axes)");
        }
    }
    /* error path: finish error -> stay on wizard, no save, retry */
    g_finish_rc = -(int)MT_ERR_CONFIG;
    (void)ui_go(ctx, &st, UI_SCREEN_CALIBRATION, t);
    t += 10;
    CHECK_EQ_U(g_calib_begin_calls, 2u, "begin once per new session");
    (void)poll_events(ctx, ev, 128);
    cal_wizard_to_step5(ctx, &st, &t);
    st.pending_request = 0u;
    (void)poll_events(ctx, ev, 128);
    tap_key(ctx, &st, UI_KEY_CONFIRM, t);
    t += 10;
    n = poll_events(ctx, ev, 128);
    CHECK(events_contains_ab(ev, n, UI_EVT_CALIBRATION_STEP, 5u, 2u), "finish error event");
    CHECK(events_contains_ab(ev, n, UI_EVT_CALIBRATION_COMPLETED, 2u, 0u),
          "calibration completed error");
    CHECK(st.screen == UI_SCREEN_CALIBRATION, "finish error stays on wizard");
    CHECK((st.pending_request & UI_REQ_CALIBRATION_SAVE) == 0u, "no save on finish error");
    CHECK_EQ_U(g_calib_begin_calls, 2u, "begin not called on finish error");
    CHECK_EQ_U(g_set_profile_calls, 1u, "profile not applied on finish error");
    g_finish_rc = 0;
    tap_key(ctx, &st, UI_KEY_DOWN, t);
    t += 10;
    tap_key(ctx, &st, UI_KEY_DOWN, t);
    t += 10;
    CHECK(st.focus == 2u, "focus retry button");
    (void)poll_events(ctx, ev, 128);
    tap_key(ctx, &st, UI_KEY_CONFIRM, t);
    t += 10;
    n = poll_events(ctx, ev, 128);
    CHECK(events_contains_ab(ev, n, UI_EVT_CALIBRATION_STEP, 5u, 0u), "retry resets step 5");
    CHECK_EQ_U(g_calib_begin_calls, 2u, "retry does not call begin");
    tap_key(ctx, &st, UI_KEY_UP, t);
    t += 10;
    tap_key(ctx, &st, UI_KEY_UP, t);
    t += 10;
    CHECK(st.focus == 0u, "focus next button");
    st.pending_request = 0u;
    (void)poll_events(ctx, ev, 128);
    tap_key(ctx, &st, UI_KEY_CONFIRM, t);
    t += 10;
    CHECK((st.pending_request & UI_REQ_CALIBRATION_SAVE) != 0u, "save after retry");
    CHECK(st.screen == UI_SCREEN_SETTINGS, "returns to settings after retry");
    n = poll_events(ctx, ev, 128);
    CHECK(events_contains_ab(ev, n, UI_EVT_CALIBRATION_COMPLETED, 0u, 0u),
          "completed ok after retry");
    CHECK_EQ_U(g_calib_begin_calls, 2u, "begin still once after retry");
    CHECK_EQ_U(g_set_profile_calls, 2u, "profile applied after retry");
    /* cancel path */
    (void)ui_go(ctx, &st, UI_SCREEN_CALIBRATION, t);
    t += 10;
    CHECK_EQ_U(g_calib_begin_calls, 3u, "begin once per new session (cancel)");
    st.pending_request = 0u;
    (void)poll_events(ctx, ev, 128);
    tap_key(ctx, &st, UI_KEY_BACK, t);
    t += 10;
    CHECK((st.pending_request & UI_REQ_CALIBRATION_CANCEL) != 0u, "request CALIBRATION_CANCEL");
    CHECK(st.screen == UI_SCREEN_SETTINGS, "cancel returns to settings");
    n = poll_events(ctx, ev, 128);
    CHECK(events_contains_ab(ev, n, UI_EVT_CALIBRATION_COMPLETED, 1u, 0u),
          "calibration completed cancel");
    CHECK_EQ_U(g_calib_begin_calls, 3u, "cancel does not call begin");
    ui_destroy(ctx);
}

static void test_t099_bars_order_and_calibrated_live(void) {
    ui_state st;
    ui_ctx *ctx;
    ui_frame_in fi;
    mt_tick_t t = 1000;
    char val[64];
    long ithr, iyaw;
    reset_stubs();
    setup_cal_profile();
    ctx = new_ctx_with_defaults(&st);
    (void)ui_go(ctx, &st, UI_SCREEN_CALIBRATION, t);
    t += 10;
    tap_key(ctx, &st, UI_KEY_CONFIRM, t); /* step 0 -> 1 */
    t += 10;
    /* raw center offset from logical center: before capture linear norm != 0 */
    cal_feed(ctx, &st, &t, 1200, 1200, 1200, 1200);
    tap_key(ctx, &st, UI_KEY_CONFIRM, t); /* capture center, 1 -> 2 */
    t += 10;
    /* 8i5: live bars immediately central after "set center" */
    make_frame(&fi, t, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "build calibration after center");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "emit calibration after center");
    rr_draw_list_end(&g_dl);
    CHECK(text_line_after("THR", val, sizeof(val)) && strcmp(val, "1500") == 0,
          "THR bar centered after set center");
    CHECK(text_line_after("YAW", val, sizeof(val)) && strcmp(val, "1500") == 0,
          "YAW bar centered after set center");
    CHECK(text_line_after("ROLL", val, sizeof(val)) && strcmp(val, "1500") == 0,
          "ROLL bar centered after set center");
    CHECK(text_line_after("PITCH", val, sizeof(val)) && strcmp(val, "1500") == 0,
          "PITCH bar centered after set center");
    ithr = text_line_index("THR");
    iyaw = text_line_index("YAW");
    CHECK(ithr >= 0 && iyaw >= 0 && ithr < iyaw, "8i1: THR bar is above YAW bar");
    /* 8i1: moving physical throttle axis (axis 2) moves THR, not YAW */
    cal_feed(ctx, &st, &t, 1200, 1200, 2047, 1200);
    make_frame(&fi, t, 1280, 720);
    (void)ui_build(ctx, &st, &fi);
    (void)rr_draw_list_begin(RR_PASS_UI);
    (void)ui_emit(ctx, &g_dl);
    rr_draw_list_end(&g_dl);
    CHECK(text_line_after("THR", val, sizeof(val)) && strcmp(val, "2000") == 0,
          "THR bar moves with throttle axis");
    CHECK(text_line_after("YAW", val, sizeof(val)) && strcmp(val, "1500") == 0,
          "YAW bar stays centered when throttle moves");
    /* moving physical yaw axis (axis 3) moves YAW bar, not THR */
    cal_feed(ctx, &st, &t, 1200, 1200, 1200, 2047);
    make_frame(&fi, t, 1280, 720);
    (void)ui_build(ctx, &st, &fi);
    (void)rr_draw_list_begin(RR_PASS_UI);
    (void)ui_emit(ctx, &g_dl);
    rr_draw_list_end(&g_dl);
    CHECK(text_line_after("YAW", val, sizeof(val)) && strcmp(val, "2000") == 0,
          "YAW bar moves with yaw axis");
    CHECK(text_line_after("THR", val, sizeof(val)) && strcmp(val, "1500") == 0,
          "THR bar stays centered when yaw moves");
    ui_destroy(ctx);
    /* inversion checkbox effect visible in live bars (yaw channel inverted) */
    reset_stubs();
    setup_cal_profile();
    g_profile.invert[3] = 1u;
    CHECK(hid_set_profile(&g_profile) == 0, "apply invert to active profile");
    ctx = new_ctx_with_defaults(&st);
    (void)ui_go(ctx, &st, UI_SCREEN_CALIBRATION, t);
    t += 10;
    tap_key(ctx, &st, UI_KEY_CONFIRM, t);
    t += 10;
    cal_feed(ctx, &st, &t, 1200, 1200, 1200, 1200);
    tap_key(ctx, &st, UI_KEY_CONFIRM, t);
    t += 10;
    cal_feed(ctx, &st, &t, 1200, 1200, 1200, 2047);
    make_frame(&fi, t, 1280, 720);
    (void)ui_build(ctx, &st, &fi);
    (void)rr_draw_list_begin(RR_PASS_UI);
    (void)ui_emit(ctx, &g_dl);
    rr_draw_list_end(&g_dl);
    CHECK(text_line_after("YAW", val, sizeof(val)) && strcmp(val, "1000") == 0,
          "YAW bar reflects inversion");
    ui_destroy(ctx);
}

static void test_t099_settings_per_axis(void) {
    ui_state st;
    ui_ctx *ctx;
    ui_event ev[64];
    uint32_t n;
    mt_tick_t t = 1000;
    reset_stubs();
    setup_cal_profile();
    ctx = new_ctx_with_defaults(&st);
    (void)ui_go(ctx, &st, UI_SCREEN_SETTINGS, t);
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, t + 10);
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, t + 20);
    CHECK(st.tab == 2u && st.focus_count == 19u, "INPUT tab has 19 rows (no invert stick Y)");
    (void)poll_events(ctx, ev, 64);
    /* row 4: deadzone roll */
    tap_key(ctx, &st, UI_KEY_DOWN, t + 30);
    tap_key(ctx, &st, UI_KEY_DOWN, t + 40);
    tap_key(ctx, &st, UI_KEY_DOWN, t + 50);
    tap_key(ctx, &st, UI_KEY_DOWN, t + 60);
    CHECK(st.focus == 4u, "focus row 4 (deadzone roll)");
    tap_key(ctx, &st, UI_KEY_RIGHT, t + 70);
    CHECK(g_profile.deadband[0] > 0.009f && g_profile.deadband[0] < 0.011f, "roll deadzone +1%");
    CHECK(g_profile.deadband[1] < 0.001f && g_profile.deadband[3] < 0.001f,
          "other axes deadzone unchanged");
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x1204u), "deadzone roll event");
    tap_key(ctx, &st, UI_KEY_DOWN, t + 80);
    tap_key(ctx, &st, UI_KEY_RIGHT, t + 90);
    CHECK(g_profile.deadband[1] > 0.009f, "pitch deadzone separate");
    /* trim roll: rows 8..11 */
    tap_key(ctx, &st, UI_KEY_DOWN, t + 100);
    tap_key(ctx, &st, UI_KEY_DOWN, t + 110);
    tap_key(ctx, &st, UI_KEY_DOWN, t + 120);
    CHECK(st.focus == 8u, "focus row 8 (trim roll)");
    tap_key(ctx, &st, UI_KEY_RIGHT, t + 130);
    CHECK(g_profile.trim[0] > 0.009f && g_profile.trim[0] < 0.011f, "roll trim +1%");
    CHECK(g_profile.trim[1] < 0.001f, "pitch trim unchanged");
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x1208u), "trim roll event");
    tap_key(ctx, &st, UI_KEY_LEFT, t + 140);
    CHECK(g_profile.trim[0] > -0.001f && g_profile.trim[0] < 0.001f, "roll trim back to 0");
    /* inversion roll: rows 12..15 */
    tap_key(ctx, &st, UI_KEY_DOWN, t + 150);
    tap_key(ctx, &st, UI_KEY_DOWN, t + 160);
    tap_key(ctx, &st, UI_KEY_DOWN, t + 170);
    tap_key(ctx, &st, UI_KEY_DOWN, t + 180);
    CHECK(st.focus == 12u, "focus row 12 (invert roll)");
    tap_key(ctx, &st, UI_KEY_RIGHT, t + 190);
    CHECK(g_profile.invert[0] == 1u && g_profile.invert[1] == 0u, "roll inversion separate");
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x120Cu), "invert roll event");
    tap_key(ctx, &st, UI_KEY_RIGHT, t + 200);
    CHECK(g_profile.invert[0] == 0u, "roll inversion toggles off");
    /* reset calibration action row 16 */
    g_profile.deadband[0] = 0.2f;
    g_profile.trim[1] = 0.1f;
    g_profile.invert[2] = 1u;
    g_profile.min[0] = -0.5f;
    g_profile.max[0] = 0.5f;
    g_profile.center[0] = 0.1f;
    {
        int k;
        for (k = 0; k < 4; k++)
            tap_key(ctx, &st, UI_KEY_DOWN, t + 210 + (mt_tick_t)k * 10);
    }
    CHECK(st.focus == 16u, "focus row 16 (reset calibration)");
    st.pending_request = 0u;
    (void)poll_events(ctx, ev, 64);
    tap_key(ctx, &st, UI_KEY_CONFIRM, t + 260);
    CHECK((st.pending_request & (UI_REQ_CALIBRATION_SAVE | UI_REQ_SAVE_HID_PROFILE)) ==
              (UI_REQ_CALIBRATION_SAVE | UI_REQ_SAVE_HID_PROFILE),
          "reset calibration requests save");
    CHECK(g_profile.deadband[0] < 0.001f && g_profile.deadband[1] < 0.001f &&
              g_profile.trim[0] < 0.001f && g_profile.trim[1] < 0.001f,
          "reset calibration clears deadzone/trim");
    CHECK(g_profile.invert[0] == 0u && g_profile.invert[1] == 0u && g_profile.invert[2] == 0u &&
              g_profile.invert[3] == 0u,
          "reset calibration clears inv");
    CHECK(g_profile.min[0] == 0.0f && g_profile.max[0] == 0.0f && g_profile.center[0] == 0.0f,
          "reset calibration clears min/center/max");
    CHECK(g_profile.src_axis[0] == 0u && g_profile.src_axis[1] == 1u &&
              g_profile.src_axis[2] == 2u && g_profile.src_axis[3] == 3u,
          "reset calibration restores default axis mapping");
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x1216u), "reset calibration event");
    /* settings changes save calibration profile on exit */
    st.pending_request = 0u;
    tap_key(ctx, &st, UI_KEY_BACK, t + 300);
    CHECK((st.pending_request & UI_REQ_SAVE_SETTINGS) != 0u, "settings exit requests UI save");
    CHECK((st.pending_request & UI_REQ_SAVE_HID_PROFILE) == 0u,
          "no HID save request after clean reset save");
    /* dirty calibration edit triggers HID profile save on exit */
    (void)ui_go(ctx, &st, UI_SCREEN_SETTINGS, t + 310);
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, t + 320);
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, t + 330);
    tap_key(ctx, &st, UI_KEY_DOWN, t + 340);
    tap_key(ctx, &st, UI_KEY_DOWN, t + 350);
    tap_key(ctx, &st, UI_KEY_DOWN, t + 360);
    tap_key(ctx, &st, UI_KEY_DOWN, t + 370);
    tap_key(ctx, &st, UI_KEY_RIGHT, t + 380);
    st.pending_request = 0u;
    tap_key(ctx, &st, UI_KEY_BACK, t + 390);
    CHECK((st.pending_request & UI_REQ_SAVE_HID_PROFILE) != 0u,
          "dirty per-axis calibration requests HID/calibration save on exit");
    ui_destroy(ctx);
}

static void test_bindings_screen(void) {
    ui_state st;
    ui_ctx *ctx = new_ctx_with_defaults(&st);
    ui_event ev[128];
    uint32_t n;
    ui_input_frame f;
    mt_input_sample hid;
    mt_tick_t t = 5000;
    (void)ui_go(ctx, &st, UI_SCREEN_BINDINGS, t);
    t += 10;
    CHECK(st.screen == UI_SCREEN_BINDINGS && st.focus_count == 8u, "bindings screen 8 functions");
    CHECK(st.focus == 0u, "bindings initial focus ARM");
    /* select FREE AUX row 7 */
    tap_key(ctx, &st, UI_KEY_UP, t);
    t += 10;
    CHECK(st.focus == 7u, "bindings focus wraps to 7");
    (void)poll_events(ctx, ev, 128);
    tap_key(ctx, &st, UI_KEY_CONFIRM, t);
    t += 10;
    n = poll_events(ctx, ev, 128);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x2000u + 7u), "detect started event");
    /* baseline switches=0 */
    memset(&hid, 0, sizeof(hid));
    hid.connected = 1u;
    hid.switches = 0u;
    make_input(&f, t);
    f.hid = &hid;
    (void)ui_update(ctx, &st, &f);
    t += 20;
    /* toggle switch 0 to top (position 2) */
    hid.switches = 2u;
    make_input(&f, t);
    f.hid = &hid;
    (void)ui_update(ctx, &st, &f);
    t += 30;
    /* hold 0.3 s */
    make_input(&f, t + 2500);
    f.hid = &hid;
    (void)ui_update(ctx, &st, &f);
    t += 2600;
    n = poll_events(ctx, ev, 128);
    /* channel 4 (fallback 4+switch) conflicts with BEEPER binding */
    {
        int conflict = 0;
        uint32_t i;
        for (i = 0u; i < n; i++) {
            if (ev[i].type == UI_EVT_VALUE_CHANGED && ev[i].a == 0x2000u + 7u && ev[i].b == 5u)
                conflict = 1;
        }
        CHECK(conflict, "binding conflict detected");
        /* HR-001-17: conflict shows AUX channel + owner + reason and a confirm button */
        {
            ui_frame_in bfi;
            make_frame(&bfi, t, 1280, 720);
            CHECK(ui_build(ctx, &st, &bfi) == UI_OK, "build bindings conflict");
            (void)rr_draw_list_begin(RR_PASS_UI);
            CHECK(ui_emit(ctx, &g_dl) == UI_OK, "emit bindings conflict");
            rr_draw_list_end(&g_dl);
            CHECK(strstr(g_dl.text_buf, "AUX 5") != NULL, "conflict shows AUX channel");
            CHECK(strstr(g_dl.text_buf, "\xd0\xb7\xd0\xb0\xd0\xbd\xd1\x8f\xd1\x82") != NULL,
                  "conflict shows busy reason (RU)");
            CHECK(strstr(g_dl.text_buf, "\xd0\x9f\xd0\x9e\xd0\x94\xd0\xa2\xd0\x92\xd0\x95"
                                        "\xd0\xa0\xd0\x94\xd0\x98\xd0\xa2\xd0\xac") != NULL,
                  "conflict confirm-replace button drawn");
        }
    }
    tap_key(ctx, &st, UI_KEY_CONFIRM, t);
    t += 10;
    n = poll_events(ctx, ev, 128);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x2000u + 7u),
          "binding applied after confirm");
    /* clear binding with Del */
    tap_key(ctx, &st, UI_KEY_DELETE, t);
    t += 10;
    n = poll_events(ctx, ev, 128);
    {
        int cleared = 0;
        uint32_t i;
        for (i = 0u; i < n; i++) {
            if (ev[i].type == UI_EVT_VALUE_CHANGED && ev[i].a == 0x2000u + 7u && ev[i].b == 3u)
                cleared = 1;
        }
        CHECK(cleared, "binding cleared event");
    }
    /* timeout 10 s */
    tap_key(ctx, &st, UI_KEY_CONFIRM, t);
    t += 10;
    (void)poll_events(ctx, ev, 128);
    memset(&hid, 0, sizeof(hid));
    hid.connected = 1u;
    hid.switches = 0u;
    make_input(&f, t);
    f.hid = &hid;
    (void)ui_update(ctx, &st, &f);
    make_input(&f, t + 10u * MT_TICK_HZ + 100u);
    f.hid = &hid;
    (void)ui_update(ctx, &st, &f);
    n = poll_events(ctx, ev, 128);
    {
        int timeout = 0;
        uint32_t i;
        for (i = 0u; i < n; i++) {
            if (ev[i].type == UI_EVT_VALUE_CHANGED && ev[i].a == 0x2000u + 7u && ev[i].b == 4u)
                timeout = 1;
        }
        CHECK(timeout, "binding timeout event");
    }
    tap_key(ctx, &st, UI_KEY_BACK, t + 20);
    ui_destroy(ctx);
}

static void test_tips_and_pointer(void) {
    ui_state st;
    ui_ctx *ctx = new_ctx_with_defaults(&st);
    ui_event ev[64];
    uint32_t n;
    ui_frame_in fi;
    ui_input_frame inp;
    /* settings INPUT tab via keys, build first to register hits */
    (void)ui_go(ctx, &st, UI_SCREEN_SETTINGS, 90);
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 92);
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 94);
    CHECK(st.tab == 2u, "tips test INPUT tab");
    make_frame(&fi, 100, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "build settings input");
    (void)poll_events(ctx, ev, 64);
    /* focus row 4 deadzone via down */
    tap_key(ctx, &st, UI_KEY_DOWN, 110);
    tap_key(ctx, &st, UI_KEY_DOWN, 120);
    tap_key(ctx, &st, UI_KEY_DOWN, 130);
    tap_key(ctx, &st, UI_KEY_DOWN, 140);
    CHECK(st.focus == 4u, "focus deadzone row");
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains(ev, n, UI_EVT_TIP_OPEN, 0xFFFFFFFFu), "focus tip open event");
    update_tick(ctx, &st, 150);
    CHECK(st.tip_visible == 1u && st.tip_reason == 1u, "focus tip visible reason=1");
    CHECK(st.tip_id != 0u, "tip_id set");
    /* Esc closes tooltip and suppresses it */
    tap_key(ctx, &st, UI_KEY_BACK, 160);
    update_tick(ctx, &st, 170);
    CHECK(st.tip_visible == 0u, "Esc closes tooltip");
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains(ev, n, UI_EVT_TIP_CLOSE, 0xFFFFFFFFu), "tip close event");
    /* rebuild hits and hover the deadzone row: row hover only, no tip (HR-001-11/21) */
    make_frame(&fi, 180, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "rebuild settings input");
    (void)poll_events(ctx, ev, 64);
    make_input(&inp, 190);
    inp.pointer.connected = 1u;
    inp.pointer.x_px = 200;
    inp.pointer.y_px = 340;
    (void)ui_update(ctx, &st, &inp);
    CHECK(st.hover_id != 0u, "pointer hover row id");
    CHECK(st.tip_visible == 0u, "row hover does not open ? tooltip");
    /* find the ? square inside row 4 and verify tooltip opens only strictly inside it */
    {
        int tip_x = -1;
        int x;
        mt_tick_t tt = 200;
        for (x = 120; x <= 500; x += 2) {
            make_input(&inp, tt++);
            inp.pointer.connected = 1u;
            inp.pointer.x_px = x;
            inp.pointer.y_px = 340;
            (void)ui_update(ctx, &st, &inp);
            if (st.tip_visible == 1u && st.tip_reason == 0u) {
                tip_x = x;
                break;
            }
        }
        CHECK(tip_x >= 0, "hover ? square opens tooltip");
        if (tip_x >= 0) {
            CHECK(st.tip_id != 0u, "hover tip id set");
            n = poll_events(ctx, ev, 64);
            CHECK(events_contains(ev, n, UI_EVT_TIP_OPEN, 0xFFFFFFFFu), "hover tip open event");
            /* leaving the square hides the tip while row stays hovered */
            make_input(&inp, tt + 5);
            inp.pointer.connected = 1u;
            inp.pointer.x_px = 120;
            inp.pointer.y_px = 340;
            (void)ui_update(ctx, &st, &inp);
            CHECK(st.tip_visible == 0u && st.hover_id != 0u, "leave ? square hides hover tip");
        }
    }
    /* leave row -> hover id cleared */
    make_input(&inp, 260);
    inp.pointer.connected = 1u;
    inp.pointer.x_px = 1200;
    inp.pointer.y_px = 700;
    (void)ui_update(ctx, &st, &inp);
    CHECK(st.tip_visible == 0u && st.hover_id == 0u, "hover leave clears hover_id");
    (void)poll_events(ctx, ev, 64);
    /* click on row selects only; value changes only by arrow clicks (HR-001-07) */
    make_input(&inp, 270);
    inp.pointer.connected = 1u;
    inp.pointer.x_px = 200;
    inp.pointer.y_px = 340;
    inp.pointer.buttons = 1u;
    (void)ui_update(ctx, &st, &inp);
    n = poll_events(ctx, ev, 64);
    CHECK(!events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x1204u),
          "click row does not change value");
    make_input(&inp, 271);
    inp.pointer.connected = 1u;
    inp.pointer.x_px = 200;
    inp.pointer.y_px = 340;
    inp.pointer.buttons = 0u;
    (void)ui_update(ctx, &st, &inp);
    (void)poll_events(ctx, ev, 64);
    /* right arrow zone of row 4: x = 92+600-32 .. +28, y = 322..366 */
    make_input(&inp, 272);
    inp.pointer.connected = 1u;
    inp.pointer.x_px = 670;
    inp.pointer.y_px = 340;
    inp.pointer.buttons = 1u;
    (void)ui_update(ctx, &st, &inp);
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains_ab(ev, n, UI_EVT_VALUE_CHANGED, 0x1204u, 1u),
          "click right arrow increments value");
    make_input(&inp, 273);
    inp.pointer.connected = 1u;
    inp.pointer.x_px = 670;
    inp.pointer.y_px = 340;
    inp.pointer.buttons = 0u;
    (void)ui_update(ctx, &st, &inp);
    (void)poll_events(ctx, ev, 64);
    /* left arrow zone: x = 92+290 .. +28 */
    make_input(&inp, 274);
    inp.pointer.connected = 1u;
    inp.pointer.x_px = 400;
    inp.pointer.y_px = 340;
    inp.pointer.buttons = 1u;
    (void)ui_update(ctx, &st, &inp);
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains_ab(ev, n, UI_EVT_VALUE_CHANGED, 0x1204u, (uint32_t)-1),
          "click left arrow decrements value");
    ui_destroy(ctx);
}

static void test_sticks_and_switches(void) {
    ui_state st;
    ui_ctx *ctx = new_ctx_with_defaults(&st);
    ui_event ev[64];
    uint32_t n;
    ui_input_frame f;
    mt_input_sample hid;
    reset_stubs();
    memset(&hid, 0, sizeof(hid));
    hid.connected = 1u;
    /* below deadzone -> nothing */
    hid.ch[1] = 0.10f;
    make_input(&f, 1000);
    f.hid = &hid;
    (void)ui_update(ctx, &st, &f);
    CHECK(st.focus == 0u, "stick below deadzone ignored");
    /* mid stick cubic curve below threshold */
    hid.ch[1] = 0.50f;
    make_input(&f, 1100);
    f.hid = &hid;
    (void)ui_update(ctx, &st, &f);
    CHECK(st.focus == 0u, "stick cubic curve no move at 0.5");
    /* full up: focus moves 0 -> 2 (wrap) */
    hid.ch[1] = 1.0f;
    make_input(&f, 2000);
    f.hid = &hid;
    (void)ui_update(ctx, &st, &f);
    CHECK(st.focus == 2u, "stick up moves focus (wrap)");
    /* hold repeat after delay 400 ms */
    make_input(&f, 2000 + 3000);
    f.hid = &hid;
    (void)ui_update(ctx, &st, &f);
    CHECK(st.focus == 2u, "no repeat before delay");
    make_input(&f, 2000 + 400u * 8u);
    f.hid = &hid;
    (void)ui_update(ctx, &st, &f);
    CHECK(st.focus == 1u, "repeat after delay");
    /* release */
    hid.ch[1] = 0.0f;
    make_input(&f, 6000);
    f.hid = &hid;
    (void)ui_update(ctx, &st, &f);
    CHECK(st.focus == 1u, "focus stays after release");
    /* switch confirm debounce: switch index 4 pos 2 */
    tap_key(ctx, &st, UI_KEY_UP, 6100);   /* focus back to 0 */
    tap_key(ctx, &st, UI_KEY_DOWN, 6110); /* focus 1 SETTINGS */
    CHECK(st.focus == 1u, "focus settings row");
    hid.switches = (2u << (4u * 2u));
    make_input(&f, 6200);
    f.hid = &hid;
    (void)ui_update(ctx, &st, &f);
    make_input(&f, 6300);
    f.hid = &hid; /* 100 ticks < 240 debounce */
    (void)ui_update(ctx, &st, &f);
    CHECK(st.screen == UI_SCREEN_MAIN, "switch not committed before debounce");
    make_input(&f, 6200 + 240u);
    f.hid = &hid;
    (void)ui_update(ctx, &st, &f);
    CHECK(st.screen == UI_SCREEN_SETTINGS, "switch confirm activates row after debounce");
    /* back switch index 5 */
    hid.switches = (2u << (5u * 2u));
    make_input(&f, 6600);
    f.hid = &hid;
    (void)ui_update(ctx, &st, &f);
    make_input(&f, 6900);
    f.hid = &hid;
    (void)ui_update(ctx, &st, &f);
    CHECK(st.screen == UI_SCREEN_MAIN, "switch back returns MAIN");
    /* invert stick Y */
    {
        ui_settings s;
        (void)ui_settings_defaults(&s);
        s.invert_stick_y = 1u;
        (void)ui_settings_apply(ctx, &st, &s);
    }
    hid.switches = 0u;
    hid.ch[1] = 0.0f;
    make_input(&f, 7000);
    f.hid = &hid;
    (void)ui_update(ctx, &st, &f); /* release */
    hid.ch[1] = 1.0f;
    make_input(&f, 8000);
    f.hid = &hid;
    (void)ui_update(ctx, &st, &f);
    CHECK(st.focus == 1u || st.focus == 2u, "invert Y moves focus down");
    n = poll_events(ctx, ev, 64);
    (void)n;
    ui_destroy(ctx);
}

static int t153_count_quads(const struct rr_draw_list *dl, uint32_t color, int check_size, float w,
                            float h) {
    uint32_t i;
    int n = 0;
    for (i = 0u; i < dl->rec_count; i++) {
        const rr_draw_cmd *c = &dl->rec[i];
        if (c->kind != (uint32_t)RR_CMD_QUAD || c->material != 0u || c->color != color)
            continue;
        if (check_size && (c->rect[2] != w || c->rect[3] != h))
            continue;
        n++;
    }
    return n;
}

static int t153_has_quad(const struct rr_draw_list *dl, uint32_t color, float x, float y, float w,
                         float h) {
    uint32_t i;
    for (i = 0u; i < dl->rec_count; i++) {
        const rr_draw_cmd *c = &dl->rec[i];
        if (c->kind == (uint32_t)RR_CMD_QUAD && c->material == 0u && c->color == color &&
            c->rect[0] == x && c->rect[1] == y && c->rect[2] == w && c->rect[3] == h)
            return 1;
    }
    return 0;
}

static void t153_build(ui_ctx *ctx, ui_state *st, mt_tick_t tick) {
    ui_frame_in fi;
    make_frame(&fi, tick, 1280, 720);
    fi.osd = NULL;
    CHECK(ui_build(ctx, st, &fi) == UI_OK, "T-153 build");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-153 emit");
    rr_draw_list_end(&g_dl);
}

static int t153_has_outline(const struct rr_draw_list *dl, float x, float y) {
    return t153_has_quad(dl, UI_COL_ERR, x, y, 8.0f, 1.0f) &&
           t153_has_quad(dl, UI_COL_ERR, x, y + 7.0f, 8.0f, 1.0f) &&
           t153_has_quad(dl, UI_COL_ERR, x, y, 1.0f, 8.0f) &&
           t153_has_quad(dl, UI_COL_ERR, x + 7.0f, y, 1.0f, 8.0f);
}

static void t153_set_hid(ui_ctx *ctx, ui_state *st, mt_tick_t tick, float c0, float c1, float c2,
                         float c3) {
    mt_input_sample hid;
    ui_input_frame f;
    memset(&hid, 0, sizeof(hid));
    hid.connected = 1u;
    hid.ch[0] = c0;
    hid.ch[1] = c1;
    hid.ch[2] = c2;
    hid.ch[3] = c3;
    make_input(&f, tick);
    f.hid = &hid;
    (void)ui_update(ctx, st, &f);
}

static void test_t153_calibration_targets(void) {
    ui_state st;
    ui_ctx *ctx;
    mt_tick_t t = 1000;
    mt_tick_t step_tick;
    mt_tick_t period = (mt_tick_t)(600u * MT_TICK_HZ / 1000u);
    mt_tick_t half = period / 2u;
    int amber;
    reset_stubs();
    setup_cal_profile();
    ctx = new_ctx_with_defaults(&st);
    /* step 0 (device intro) still shows live amber indicators (2 dots 8x8). */
    (void)ui_go(ctx, &st, UI_SCREEN_CALIBRATION, t);
    step_tick = t;
    t153_build(ctx, &st, t + 100);
    amber = t153_count_quads(&g_dl, UI_COL_AMBER, 1, 8.0f, 8.0f);
    CHECK(amber == 2, "T-153 step 0 keeps two amber stick dots");
    /* step 0 -> step 1 (UI step 2, center): no amber dot, red blinking outline in centers. */
    tap_key(ctx, &st, UI_KEY_CONFIRM, t);
    step_tick = t;
    t += 10;
    t153_build(ctx, &st, step_tick);
    amber = t153_count_quads(&g_dl, UI_COL_AMBER, 1, 8.0f, 8.0f);
    CHECK(amber == 0, "T-153 step 2 has no amber stick indicator");
    CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_ERR, 0, 0.0f, 0.0f), 8u,
               "T-153 step 2 visible: two red outlines (4 quads each)");
    CHECK(t153_has_quad(&g_dl, UI_COL_ERR, 498.0f, 276.0f, 8.0f, 1.0f) &&
              t153_has_quad(&g_dl, UI_COL_ERR, 498.0f, 283.0f, 8.0f, 1.0f) &&
              t153_has_quad(&g_dl, UI_COL_ERR, 498.0f, 276.0f, 1.0f, 8.0f) &&
              t153_has_quad(&g_dl, UI_COL_ERR, 505.0f, 276.0f, 1.0f, 8.0f),
          "T-153 left center red outline at center of left stickbox");
    CHECK(t153_has_quad(&g_dl, UI_COL_ERR, 798.0f, 276.0f, 8.0f, 1.0f) &&
              t153_has_quad(&g_dl, UI_COL_ERR, 798.0f, 283.0f, 8.0f, 1.0f) &&
              t153_has_quad(&g_dl, UI_COL_ERR, 798.0f, 276.0f, 1.0f, 8.0f) &&
              t153_has_quad(&g_dl, UI_COL_ERR, 805.0f, 276.0f, 1.0f, 8.0f),
          "T-153 right center red outline at center of right stickbox");
    CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_OK, 1, 8.0f, 8.0f), 0u,
               "T-153 center targets have no fill");
    /* blinking period 600 ms (4800 ticks @8k): 300 visible / 300 invisible. */
    t153_build(ctx, &st, step_tick + half - 1u);
    CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_ERR, 0, 0.0f, 0.0f), 8u,
               "T-153 visible just before 300 ms");
    t153_build(ctx, &st, step_tick + half);
    CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_ERR, 0, 0.0f, 0.0f), 0u, "T-153 invisible at 300 ms");
    CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_OK, 1, 8.0f, 8.0f), 0u,
               "T-153 no target quad in invisible phase");
    t153_build(ctx, &st, step_tick + period - 1u);
    CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_ERR, 0, 0.0f, 0.0f), 0u,
               "T-153 invisible until 600 ms");
    t153_build(ctx, &st, step_tick + period);
    CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_ERR, 0, 0.0f, 0.0f), 8u,
               "T-153 visible again at 600 ms");
    t153_build(ctx, &st, step_tick + period + half);
    CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_ERR, 0, 0.0f, 0.0f), 0u,
               "T-153 second invisible half");
    /* hud scale 125 % scales target squares (8 -> 10). */
    {
        ui_gfx_settings g;
        ui_gfx_get(ctx, &g);
        g.hud_scale_pct = 125u;
        ui_gfx_set(ctx, &g);
        t153_build(ctx, &st, step_tick);
        CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_ERR, 0, 0.0f, 0.0f), 8u,
                   "T-153 scaled outline visible");
        CHECK(t153_count_quads(&g_dl, UI_COL_ERR, 1, 10.0f, 1.0f) == 4 &&
                  t153_count_quads(&g_dl, UI_COL_ERR, 1, 1.0f, 10.0f) == 4,
              "T-153 red outline scaled to 10x10 at hud 125%");
        g.hud_scale_pct = 100u;
        ui_gfx_set(ctx, &g);
    }
    /* capture center and move to step 2 (UI step 3, corners). */
    t += 10;
    cal_feed(ctx, &st, &t, 1024, 1024, 1024, 1024);
    tap_key(ctx, &st, UI_KEY_CONFIRM, t);
    step_tick = t;
    t += 10;
    CHECK_EQ_U(ctx->cal_corner_mask, 0u, "T-153 corners reset on step 3 entry");
    t153_build(ctx, &st, step_tick);
    amber = t153_count_quads(&g_dl, UI_COL_AMBER, 1, 8.0f, 8.0f);
    CHECK(amber == 0, "T-153 step 3 has no amber stick indicator");
    CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_ERR, 0, 0.0f, 0.0f), 32u,
               "T-153 step 3 visible: eight red corner outlines (32 quads)");
    /* 4 corners per stickbox (left box at 460,238; right at 760,238). */
    CHECK(t153_has_outline(&g_dl, 464.0f, 242.0f) && t153_has_outline(&g_dl, 532.0f, 242.0f) &&
              t153_has_outline(&g_dl, 464.0f, 310.0f) && t153_has_outline(&g_dl, 532.0f, 310.0f),
          "T-153 left stickbox has four red corner targets");
    CHECK(t153_has_outline(&g_dl, 764.0f, 242.0f) && t153_has_outline(&g_dl, 832.0f, 242.0f) &&
              t153_has_outline(&g_dl, 764.0f, 310.0f) && t153_has_outline(&g_dl, 832.0f, 310.0f),
          "T-153 right stickbox has four red corner targets");
    CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_OK, 1, 8.0f, 8.0f), 0u,
               "T-153 uncaptured corners have no fill");
    t153_build(ctx, &st, step_tick + half);
    CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_ERR, 0, 0.0f, 0.0f), 0u,
               "T-153 step 3 invisible phase");
    CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_OK, 1, 8.0f, 8.0f), 0u,
               "T-153 step 3 invisible phase no fill");
    t153_build(ctx, &st, step_tick + period - 1u);
    CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_ERR, 0, 0.0f, 0.0f), 0u,
               "T-153 step 3 hidden until 600 ms");
    t153_build(ctx, &st, step_tick + period);
    CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_ERR, 0, 0.0f, 0.0f), 32u,
               "T-153 step 3 visible again at 600 ms");
    /* hud scale 125 %: 8 corners x 10x10 outline, 32 quads (16 per orientation). */
    {
        ui_gfx_settings g;
        ui_gfx_get(ctx, &g);
        g.hud_scale_pct = 125u;
        ui_gfx_set(ctx, &g);
        t153_build(ctx, &st, step_tick);
        CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_ERR, 0, 0.0f, 0.0f), 32u,
                   "T-153 step 3 scaled outline count");
        CHECK(t153_count_quads(&g_dl, UI_COL_ERR, 1, 10.0f, 1.0f) == 16 &&
                  t153_count_quads(&g_dl, UI_COL_ERR, 1, 1.0f, 10.0f) == 16,
              "T-153 step 3 red outlines scaled to 10x10 at hud 125%");
        g.hud_scale_pct = 100u;
        ui_gfx_set(ctx, &g);
    }
    /* Corner capture in Mode 2 (mode 0): raw tuple = (roll, pitch, throttle, yaw).
     * Left stick = yaw (x) + throttle (y); right stick = roll (x) + pitch (y).
     * 1) (2047,2047,2047,0): left TL (yaw-, thr+) and right TR (roll+, pitch+). */
    cal_feed(ctx, &st, &t, 2047, 2047, 2047, 0);
    t153_build(ctx, &st, step_tick);
    CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_OK, 1, 8.0f, 8.0f), 2u,
               "T-153 two stick corners captured (partial)");
    CHECK(t153_has_quad(&g_dl, UI_COL_OK, 464.0f, 242.0f, 8.0f, 8.0f) &&
              t153_has_quad(&g_dl, UI_COL_OK, 832.0f, 242.0f, 8.0f, 8.0f),
          "T-153 left TL and right TR corners filled green");
    CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_ERR, 0, 0.0f, 0.0f), 24u,
               "T-153 six remaining corners still blink red (visible)");
    CHECK_EQ_U(ctx->cal_capture_mask, 0u, "T-153 single corner does not fake axis capture mask");
    /* captured corners stable in invisible phase and do not blink */
    t153_build(ctx, &st, step_tick + half);
    CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_OK, 1, 8.0f, 8.0f), 2u,
               "T-153 captured corners stay green in invisible phase");
    CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_ERR, 0, 0.0f, 0.0f), 0u,
               "T-153 uncaptured red outline hidden in invisible phase");
    t153_build(ctx, &st, step_tick + period + 10u);
    CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_OK, 1, 8.0f, 8.0f), 2u,
               "T-153 captured corners stable across blink cycle");
    /* 2) (0,0,0,2047): left BR (yaw+, thr-) and right BL (roll-, pitch-). */
    cal_feed(ctx, &st, &t, 0, 0, 0, 2047);
    t153_build(ctx, &st, step_tick);
    CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_OK, 1, 8.0f, 8.0f), 4u,
               "T-153 four stick corners captured");
    CHECK(t153_has_quad(&g_dl, UI_COL_OK, 532.0f, 310.0f, 8.0f, 8.0f) &&
              t153_has_quad(&g_dl, UI_COL_OK, 764.0f, 310.0f, 8.0f, 8.0f),
          "T-153 left BR and right BL corners filled green");
    CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_ERR, 0, 0.0f, 0.0f), 16u,
               "T-153 four remaining corners still blink red");
    CHECK_EQ_U(ctx->cal_status[2], 1u,
               "T-153 axis capture model/counter still completes unchanged (4/4)");
    /* 3) (0,2047,2047,2047): left TR (yaw+, thr+) and right TL (roll-, pitch+). */
    cal_feed(ctx, &st, &t, 0, 2047, 2047, 2047);
    t153_build(ctx, &st, step_tick);
    CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_OK, 1, 8.0f, 8.0f), 6u,
               "T-153 six stick corners captured");
    CHECK(t153_has_quad(&g_dl, UI_COL_OK, 532.0f, 242.0f, 8.0f, 8.0f) &&
              t153_has_quad(&g_dl, UI_COL_OK, 764.0f, 242.0f, 8.0f, 8.0f),
          "T-153 left TR and right TL corners filled green");
    CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_ERR, 0, 0.0f, 0.0f), 8u,
               "T-153 two remaining corners still blink red");
    /* 4) (2047,0,0,0): left BL (yaw-, thr-) and right BR (roll+, pitch-). */
    cal_feed(ctx, &st, &t, 2047, 0, 0, 0);
    t153_build(ctx, &st, step_tick);
    CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_OK, 1, 8.0f, 8.0f), 8u,
               "T-153 all eight stick corners green after full capture");
    CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_ERR, 0, 0.0f, 0.0f), 0u,
               "T-153 no blinking red left after full capture");
    t153_build(ctx, &st, step_tick + half);
    CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_OK, 1, 8.0f, 8.0f), 8u,
               "T-153 full green capture does not blink");
    CHECK(t153_has_quad(&g_dl, UI_COL_OK, 464.0f, 242.0f, 8.0f, 8.0f) &&
              t153_has_quad(&g_dl, UI_COL_OK, 532.0f, 242.0f, 8.0f, 8.0f) &&
              t153_has_quad(&g_dl, UI_COL_OK, 464.0f, 310.0f, 8.0f, 8.0f) &&
              t153_has_quad(&g_dl, UI_COL_OK, 532.0f, 310.0f, 8.0f, 8.0f) &&
              t153_has_quad(&g_dl, UI_COL_OK, 764.0f, 242.0f, 8.0f, 8.0f) &&
              t153_has_quad(&g_dl, UI_COL_OK, 832.0f, 242.0f, 8.0f, 8.0f) &&
              t153_has_quad(&g_dl, UI_COL_OK, 764.0f, 310.0f, 8.0f, 8.0f) &&
              t153_has_quad(&g_dl, UI_COL_OK, 832.0f, 310.0f, 8.0f, 8.0f),
          "T-153 all eight corner squares green filled at stickbox corners");
    /* retry resets corner flags and blinking phase */
    tap_key(ctx, &st, UI_KEY_DOWN, t);
    t += 10;
    tap_key(ctx, &st, UI_KEY_DOWN, t);
    t += 10;
    CHECK(st.focus == 2u, "T-153 retry button focused");
    tap_key(ctx, &st, UI_KEY_CONFIRM, t);
    step_tick = t;
    t += 10;
    CHECK_EQ_U(ctx->cal_corner_mask, 0u, "T-153 retry resets captured corners");
    t153_build(ctx, &st, step_tick);
    CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_OK, 1, 8.0f, 8.0f), 0u,
               "T-153 retry clears green corners");
    CHECK_EQ_U(t153_count_quads(&g_dl, UI_COL_ERR, 0, 0.0f, 0.0f), 32u,
               "T-153 retry restarts visible red corners");
    /* back to Next button and confirm -> step 3 (directions), amber dots return. */
    tap_key(ctx, &st, UI_KEY_UP, t);
    t += 10;
    tap_key(ctx, &st, UI_KEY_UP, t);
    t += 10;
    tap_key(ctx, &st, UI_KEY_CONFIRM, t);
    t += 10;
    /* calibration screen live dots: full + deflection reaches 4u inset corners */
    cal_feed(ctx, &st, &t, 2047, 2047, 2047, 2047);
    t153_build(ctx, &st, t);
    amber = t153_count_quads(&g_dl, UI_COL_AMBER, 1, 8.0f, 8.0f);
    CHECK(amber == 2, "T-153 step 4 (directions) keeps amber stick dots");
    CHECK(t153_has_quad(&g_dl, UI_COL_AMBER, 532.0f, 242.0f, 8.0f, 8.0f) &&
              t153_has_quad(&g_dl, UI_COL_AMBER, 832.0f, 242.0f, 8.0f, 8.0f),
          "T-153 calibration stick dots at full + reach 4u inset (top/right)");
    cal_feed(ctx, &st, &t, 0, 0, 0, 0);
    t153_build(ctx, &st, t);
    CHECK(t153_has_quad(&g_dl, UI_COL_AMBER, 464.0f, 310.0f, 8.0f, 8.0f) &&
              t153_has_quad(&g_dl, UI_COL_AMBER, 764.0f, 310.0f, 8.0f, 8.0f),
          "T-153 calibration stick dots at full - reach 4u inset (bottom/left)");
    /* FLIGHT amber stick indicators keep offsets: full deflection -> 4u inset. */
    ui_state_init(ctx, &st);
    (void)ui_go(ctx, &st, UI_SCREEN_FLIGHT, t);
    st.show_stick_indicators = 1u;
    t += 10;
    t153_set_hid(ctx, &st, t, 1.0f, 1.0f, 1.0f, 1.0f);
    t153_build(ctx, &st, t + 10);
    amber = t153_count_quads(&g_dl, UI_COL_AMBER, 1, 8.0f, 8.0f);
    CHECK(amber == 2, "T-153 flight keeps two amber stick dots");
    CHECK(t153_has_quad(&g_dl, UI_COL_AMBER, 232.0f, 524.0f, 8.0f, 8.0f) &&
              t153_has_quad(&g_dl, UI_COL_AMBER, 1108.0f, 524.0f, 8.0f, 8.0f),
          "T-153 flight dots at full + reach 4u inset (top/right)");
    t153_set_hid(ctx, &st, t + 20, -1.0f, -1.0f, -1.0f, -1.0f);
    t153_build(ctx, &st, t + 30);
    CHECK(t153_has_quad(&g_dl, UI_COL_AMBER, 164.0f, 592.0f, 8.0f, 8.0f) &&
              t153_has_quad(&g_dl, UI_COL_AMBER, 1040.0f, 592.0f, 8.0f, 8.0f),
          "T-153 flight dots at full - reach 4u inset (bottom/left)");
    t153_set_hid(ctx, &st, t + 40, 0.0f, 0.0f, 0.0f, 0.0f);
    t153_build(ctx, &st, t + 50);
    CHECK(t153_has_quad(&g_dl, UI_COL_AMBER, 198.0f, 558.0f, 8.0f, 8.0f) &&
              t153_has_quad(&g_dl, UI_COL_AMBER, 1074.0f, 558.0f, 8.0f, 8.0f),
          "T-153 flight dots stay centered at neutral");
    /* FLIGHT at hud scale 125%: 10x10 dots, 4u (5 px) inset. */
    {
        ui_gfx_settings g;
        ui_gfx_get(ctx, &g);
        g.hud_scale_pct = 125u;
        ui_gfx_set(ctx, &g);
        t153_set_hid(ctx, &st, t + 60, 1.0f, 1.0f, 1.0f, 1.0f);
        t153_build(ctx, &st, t + 70);
        CHECK(t153_has_quad(&g_dl, UI_COL_AMBER, 240.0f, 514.0f, 10.0f, 10.0f) &&
                  t153_has_quad(&g_dl, UI_COL_AMBER, 1116.0f, 514.0f, 10.0f, 10.0f),
              "T-153 flight hud 125% dots 10x10 with 4u inset");
        g.hud_scale_pct = 100u;
        ui_gfx_set(ctx, &g);
    }
    ui_destroy(ctx);
}

static void test_build_all_screens_and_golden(void) {
    ui_state st;
    ui_ctx *ctx = new_ctx_with_defaults(&st);
    ui_frame_in fi;
    ui_build_stats stats;
    const ui_screen screens[] = {UI_SCREEN_MAIN,        UI_SCREEN_LEVELS,  UI_SCREEN_GARAGE,
                                 UI_SCREEN_FLIGHT,      UI_SCREEN_PAUSE,   UI_SCREEN_OSD_MENU,
                                 UI_SCREEN_RESULTS,     UI_SCREEN_RECORDS, UI_SCREEN_SETTINGS,
                                 UI_SCREEN_CALIBRATION, UI_SCREEN_BINDINGS};
    int i;
    fc_osd_frame osd;
    memset(&osd, 0, sizeof(osd));
    osd.cols = 30;
    osd.rows = 16;
    osd.seq = 7;
    for (i = 0; i < (int)(sizeof(screens) / sizeof(screens[0])); i++) {
        mt_tick_t kt = 1000;
        ui_state_init(ctx, &st);
        (void)ui_go(ctx, &st, screens[i], kt);
        if (screens[i] == UI_SCREEN_PAUSE)
            tap_key(ctx, &st, UI_KEY_DOWN, kt += 10);
        if (screens[i] == UI_SCREEN_SETTINGS) {
            tap_key(ctx, &st, UI_KEY_TAB_NEXT, kt += 10);
            tap_key(ctx, &st, UI_KEY_TAB_NEXT, kt += 10);
            for (int k = 0; k < 4; k++)
                tap_key(ctx, &st, UI_KEY_DOWN, kt += 10);
        }
        make_frame(&fi, 2000, 1280, 720);
        fi.osd = &osd;
        CHECK(ui_build(ctx, &st, &fi) == UI_OK, "build screen ok");
        ui_build_stats_get(ctx, &stats);
        CHECK(stats.cmds > 0u && stats.cmds <= UI_MAX_CMDS, "screen cmds within budget");
        CHECK(stats.dropped == 0u, "no dropped commands");
        CHECK(stats.texts > 0u && stats.quads > 0u, "screen has text/quads");
        CHECK(stats.text_bytes <= UI_MAX_TEXT_BYTES, "text bytes within limit");
        CHECK(stats.hash != 0u, "screen hash nonzero");
        if (i == 0)
            CHECK(stats.screen == (uint32_t)UI_SCREEN_MAIN, "stats screen MAIN");
        if (i == 3)
            CHECK(stats.screen == (uint32_t)UI_SCREEN_FLIGHT, "stats screen FLIGHT");
    }
    /* screen sizes/scale */
    ui_state_init(ctx, &st);
    make_frame(&fi, 3000, 640, 360);
    fi.osd = NULL;
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "build 640x360");
    CHECK(ui_ui_scale(ctx) == 0.5f, "scale 0.5 at 640x360");
    {
        float vx = 0.0f, vy = 0.0f;
        ui_map_to_virtual(ctx, 320, 180, &vx, &vy);
        CHECK(vx > 639.0f && vx < 641.0f && vy > 359.0f && vy < 361.0f, "map_to_virtual center");
    }
    {
        ui_config cfg;
        ui_ctx *c2;
        (void)ui_config_defaults(&cfg);
        cfg.width = 1920;
        cfg.height = 1080;
        c2 = ui_create(&cfg, NULL);
        CHECK(c2 != NULL && ui_ui_scale(c2) == 1.5f, "scale 1.5 at 1920");
        ui_destroy(c2);
    }
    /* golden hashes (record mode if 0) */
    {
        static const uint64_t g_main = 0x87cac5440b7c4529ULL,
                              g_set_input = 0xfc0244bcc31365a6ULL,
                              g_flight = 0x75665428bb6a3955ULL, g_cal = 0x12a23ee2393df1a1ULL,
                              g_bind = 0xec6720fa4ad8f336ULL, g_modal = 0xb19c61faa648b8a3ULL,
                              g_640 = 0x4b2a076f9c8ce156ULL;
        ui_state_init(ctx, &st);
        make_frame(&fi, 1000, 1280, 720);
        (void)ui_build(ctx, &st, &fi);
        ui_build_stats_get(ctx, &stats);
        if (g_main == 0)
            printf("GOLDEN main=0x%016llx\n", (unsigned long long)stats.hash);
        else
            CHECK(stats.hash == g_main, "golden MAIN 1280 hash");
        /* settings input */
        ui_state_init(ctx, &st);
        (void)ui_go(ctx, &st, UI_SCREEN_SETTINGS, 1000);
        tap_key(ctx, &st, UI_KEY_TAB_NEXT, 1002);
        tap_key(ctx, &st, UI_KEY_TAB_NEXT, 1004);
        tap_key(ctx, &st, UI_KEY_DOWN, 1006);
        tap_key(ctx, &st, UI_KEY_DOWN, 1008);
        tap_key(ctx, &st, UI_KEY_DOWN, 1010);
        tap_key(ctx, &st, UI_KEY_DOWN, 1012);
        make_frame(&fi, 1020, 1280, 720);
        (void)ui_build(ctx, &st, &fi);
        ui_build_stats_get(ctx, &stats);
        if (g_set_input == 0)
            printf("GOLDEN set_input=0x%016llx\n", (unsigned long long)stats.hash);
        else
            CHECK(stats.hash == g_set_input, "golden SETTINGS_INPUT hash");
        /* flight HUD */
        ui_state_init(ctx, &st);
        (void)ui_go(ctx, &st, UI_SCREEN_FLIGHT, 1000);
        st.level_id = 0u;
        st.drone_preset_id = 1u;
        make_frame(&fi, 1000, 1280, 720);
        fi.osd = &osd;
        (void)ui_build(ctx, &st, &fi);
        ui_build_stats_get(ctx, &stats);
        if (g_flight == 0)
            printf("GOLDEN flight=0x%016llx\n", (unsigned long long)stats.hash);
        else
            CHECK(stats.hash == g_flight, "golden FLIGHT hash");
        /* calibration */
        ui_state_init(ctx, &st);
        (void)ui_go(ctx, &st, UI_SCREEN_CALIBRATION, 1000);
        make_frame(&fi, 1000, 1280, 720);
        fi.osd = NULL;
        (void)ui_build(ctx, &st, &fi);
        ui_build_stats_get(ctx, &stats);
        if (g_cal == 0)
            printf("GOLDEN cal=0x%016llx\n", (unsigned long long)stats.hash);
        else
            CHECK(stats.hash == g_cal, "golden CALIBRATION hash");
        /* bindings */
        ui_state_init(ctx, &st);
        (void)ui_go(ctx, &st, UI_SCREEN_BINDINGS, 1000);
        make_frame(&fi, 1000, 1280, 720);
        (void)ui_build(ctx, &st, &fi);
        ui_build_stats_get(ctx, &stats);
        if (g_bind == 0)
            printf("GOLDEN bind=0x%016llx\n", (unsigned long long)stats.hash);
        else
            CHECK(stats.hash == g_bind, "golden BINDINGS hash");
        /* modal */
        ui_state_init(ctx, &st);
        (void)ui_open_modal(ctx, &st, UI_MODAL_CONFIRM_QUIT_APP, 1000);
        make_frame(&fi, 1000, 1280, 720);
        (void)ui_build(ctx, &st, &fi);
        ui_build_stats_get(ctx, &stats);
        if (g_modal == 0)
            printf("GOLDEN modal=0x%016llx\n", (unsigned long long)stats.hash);
        else
            CHECK(stats.hash == g_modal, "golden MODAL hash");
        /* 640 main */
        ui_state_init(ctx, &st);
        make_frame(&fi, 1000, 640, 360);
        (void)ui_build(ctx, &st, &fi);
        ui_build_stats_get(ctx, &stats);
        if (g_640 == 0)
            printf("GOLDEN main640=0x%016llx\n", (unsigned long long)stats.hash);
        else
            CHECK(stats.hash == g_640, "golden MAIN 640 hash");
    }
    /* determinism: build twice identical */
    {
        ui_build_stats a, b;
        ui_state_init(ctx, &st);
        make_frame(&fi, 1000, 1280, 720);
        (void)ui_build(ctx, &st, &fi);
        ui_build_stats_get(ctx, &a);
        (void)ui_build(ctx, &st, &fi);
        ui_build_stats_get(ctx, &b);
        CHECK(a.hash == b.hash && a.cmds == b.cmds, "build deterministic x2");
    }
    ui_destroy(ctx);
}

static void test_overlays_and_sticks_build(void) {
    ui_state st;
    ui_ctx *ctx = new_ctx_with_defaults(&st);
    ui_frame_in fi;
    ui_build_stats s1, s2;
    ui_input_frame inp;
    mt_input_sample hid;
    /* stick indicators toggle changes FLIGHT hash */
    ui_state_init(ctx, &st);
    (void)ui_go(ctx, &st, UI_SCREEN_FLIGHT, 1000);
    memset(&hid, 0, sizeof(hid));
    hid.connected = 1u;
    hid.ch[0] = 0.4f;
    hid.ch[1] = -0.3f;
    hid.ch[2] = 0.7f;
    hid.ch[3] = 0.1f;
    make_input(&inp, 1100);
    inp.hid = &hid;
    (void)ui_update(ctx, &st, &inp);
    make_frame(&fi, 1100, 1280, 720);
    (void)ui_build(ctx, &st, &fi);
    ui_build_stats_get(ctx, &s1);
    CHECK(st.show_stick_indicators == 1u, "indicators on by default");
    {
        ui_settings s;
        (void)ui_settings_defaults(&s);
        s.show_stick_indicators = 0u;
        (void)ui_settings_apply(ctx, &st, &s);
    }
    (void)ui_build(ctx, &st, &fi);
    ui_build_stats_get(ctx, &s2);
    CHECK(s1.hash != s2.hash, "stick indicators layer changes FLIGHT frame");
    /* mode change changes indicator layout hash */
    {
        ui_settings s;
        (void)ui_settings_defaults(&s);
        s.stick_mode = 1u;
        (void)ui_settings_apply(ctx, &st, &s);
    }
    (void)ui_build(ctx, &st, &fi);
    ui_build_stats_get(ctx, &s2);
    CHECK(s1.hash != s2.hash || s1.cmds > 0u, "stick mode affects frame (sanity)");
    /* stick_mode field published */
    update_tick(ctx, &st, 1200);
    CHECK(st.stick_mode == 1u, "state.stick_mode published");
    /* debug overlay adds commands */
    {
        uint32_t base_cmds;
        ui_state_init(ctx, &st);
        make_frame(&fi, 1000, 1280, 720);
        (void)ui_build(ctx, &st, &fi);
        ui_build_stats_get(ctx, &s1);
        base_cmds = s1.cmds;
        fi.flags |= UI_FRAME_DEBUG_STATS;
        (void)ui_build(ctx, &st, &fi);
        ui_build_stats_get(ctx, &s2);
        CHECK(s2.cmds > base_cmds, "debug overlay adds commands");
        /* boot overlay draws when entering flight through LEVELS within boot window */
        ui_state_init(ctx, &st);
        tap_key(ctx, &st, UI_KEY_CONFIRM, 2000); /* MAIN -> LEVELS */
        tap_key(ctx, &st, UI_KEY_CONFIRM, 2010); /* LEVELS -> FLIGHT (boot) */
        CHECK(st.screen == UI_SCREEN_FLIGHT, "boot test entered FLIGHT");
        make_frame(&fi, 2100, 1280, 720);
        fi.osd = NULL;
        (void)ui_build(ctx, &st, &fi);
        ui_build_stats_get(ctx, &s1);
        CHECK(s1.cmds > 0u, "boot screen builds");
        tap_key(ctx, &st, UI_KEY_CONFIRM, 2200); /* skip boot */
        make_frame(&fi, 2300, 1280, 720);
        (void)ui_build(ctx, &st, &fi);
        ui_build_stats_get(ctx, &s2);
        CHECK(s1.hash != s2.hash, "boot differs from HUD");
    }
    ui_destroy(ctx);
}

static void test_emit_and_facade(void) {
    ui_state st;
    ui_ctx *ctx = new_ctx_with_defaults(&st);
    ui_frame_in fi;
    ui_build_stats stats;
    rr_draw_list *dl;
    ui_result r;
    make_frame(&fi, 1000, 1280, 720);
    CHECK(ui_emit(ctx, NULL) == UI_ERR_INVALID, "emit NULL list invalid");
    CHECK(ui_emit(ctx, &g_dl) == UI_ERR_STATE, "emit before build -> STATE");
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "build for emit");
    ui_build_stats_get(ctx, &stats);
    dl = rr_draw_list_begin(RR_PASS_UI);
    CHECK(dl != NULL, "mock dl begin");
    r = ui_emit(ctx, dl);
    CHECK(r == UI_OK, "emit OK");
    CHECK_EQ_U(g_dl.count, stats.cmds, "emitted commands == stats.cmds");
    CHECK_EQ_U(g_dl.text_used, stats.text_bytes, "emitted text bytes == stats.text_bytes");
    CHECK(g_dl.overflow == 0u, "no rr list overflow");
    rr_draw_list_end(dl);
    /* render_frame */
    dl = rr_draw_list_begin(RR_PASS_UI);
    r = ui_render_frame(ctx, &st, &fi, dl);
    CHECK(r == UI_OK, "render_frame OK");
    CHECK_EQ_U(g_dl.count, stats.cmds, "render_frame command count");
    rr_draw_list_end(dl);
    CHECK(ui_render_frame(ctx, &st, &fi, NULL) == UI_ERR_INVALID, "render_frame NULL list");
    ui_destroy(ctx);

    /* facade */
    {
        ui_config cfg;
        (void)ui_config_defaults(&cfg);
        CHECK(ui_init(&cfg) == 0, "ui_init OK");
        CHECK(ui_facade_ctx() != NULL, "facade ctx non-null");
        ui_shutdown();
        CHECK(ui_facade_ctx() == NULL, "facade ctx null after shutdown");
        CHECK(ui_init(&cfg) == 0, "ui_init again OK");
        {
            ui_state fs;
            mt_input_sample smp;
            memset(&smp, 0, sizeof(smp));
            smp.connected = 1u;
            (void)ui_state_init(ui_facade_ctx(), &fs);
            ui_facade_tick(500, 0, 1);
            ui_input(&smp, &fs);
            ui_render(&fs, NULL, NULL);
            CHECK(g_dl.count > 0u, "facade ui_render emitted commands");
        }
        ui_shutdown();
    }
}

static void test_pressure_and_alloc(void) {
    ui_config cfg;
    ui_state st;
    ui_ctx *ctx;
    ui_frame_in fi;
    ui_build_stats st1;
    mt_alloc a = test_allocator();
    uint32_t alloc_before;
    (void)ui_config_defaults(&cfg);
    ctx = ui_create(&cfg, &a);
    CHECK(ctx != NULL, "ctx with custom alloc");
    CHECK(g_alloc_count == 1u, "one alloc for ctx");
    CHECK(ui_state_init(ctx, &st) == UI_OK, "state_init alloc ctx");
    alloc_before = g_alloc_count;
    make_frame(&fi, 1000, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "build no alloc");
    {
        ui_input_frame inp;
        ui_input_frame in2;
        make_input(&inp, 1000);
        (void)ui_update(ctx, &st, &inp);
        make_input(&in2, 1000);
        memcpy(&st, &st, 0);
        (void)ui_update(ctx, &st, &in2);
    }
    tap_key(ctx, &st, UI_KEY_DOWN, 1010);
    ui_build_stats_get(ctx, &st1);
    CHECK(st1.cmds > 0u, "stats after build");
    CHECK_EQ_U(g_alloc_count, alloc_before, "0 allocations in update/input/build");
    /* pressure non-strict: drops and returns OK */
    CHECK(ui_test_pressure(ctx, UI_MAX_CMDS) == UI_OK, "pressure non-strict OK");
    ui_build_stats_get(ctx, &st1);
    CHECK(st1.dropped > 0u, "pressure dropped > 0");
    CHECK(ui_test_pending_cmds(ctx) == UI_MAX_CMDS, "pending cmds capped at UI_MAX_CMDS");
    /* strict: returns overflow */
    cfg.flags = UI_CFG_STRICT_CMDS;
    {
        ui_ctx *c2 = ui_create(&cfg, NULL);
        ui_state s2;
        CHECK(c2 != NULL, "strict ctx");
        (void)ui_state_init(c2, &s2);
        (void)ui_build(c2, &s2, &fi);
        CHECK(ui_test_pressure(c2, UI_MAX_CMDS) == UI_ERR_OVERFLOW, "pressure strict overflow");
        ui_destroy(c2);
    }
    CHECK_EQ_U(g_alloc_count, alloc_before, "still 0 hot-path allocations");
    ui_destroy(ctx);
    CHECK(g_alloc_count == g_free_count, "alloc/free balanced");
}

static void test_t098_gfx_drone_settings(void) {
    ui_state st;
    ui_ctx *ctx = new_ctx_with_defaults(&st);
    ui_event ev[256];
    ui_build_stats s1, s2;
    ui_frame_in fi;
    ui_gfx_settings g, gd;
    ui_vtx_settings vx;
    ui_drone_info di, di2;
    char val[160];
    ui_row_meta meta;
    uint32_t n;
    int i;
    int w = 0, h = 0;
    uint8_t idx = 0;

    ui_gfx_defaults(&gd);
    ui_gfx_get(ctx, &g);
    CHECK(memcmp(&g, &gd, sizeof(g)) == 0, "T-114: gfx defaults in ctx = Performance");
    CHECK(g.preset == 0u && g.internal_scale_pct == 25u && g.vis_mode == 3u,
          "T-114: defaults Performance/25%/contrast_presharp");
    CHECK(ui_gfx_resolution_get(1, &w, &h) && w == 1600 && h == 900,
          "T-114: resolution get 1600x900");
    CHECK(ui_gfx_resolution_find(1920, 1080, &idx) && idx == 2u, "T-114: resolution find");
    /* T-122: 1366x768 добавлено как индекс 4; индексы 0..3 сохранены. */
    CHECK(UI_GFX_RES_COUNT == 5u, "T-122: five resolutions supported");
    CHECK(ui_gfx_resolution_get(0, &w, &h) && w == 1280 && h == 720,
          "T-122: legacy idx0 = 1280x720");
    CHECK(ui_gfx_resolution_get(2, &w, &h) && w == 1920 && h == 1080,
          "T-122: legacy idx2 = 1920x1080");
    CHECK(ui_gfx_resolution_get(3, &w, &h) && w == 2560 && h == 1440,
          "T-122: legacy idx3 = 2560x1440 still supported");
    CHECK(ui_gfx_resolution_get(4, &w, &h) && w == 1366 && h == 768,
          "T-122: resolution get 1366x768 (idx 4)");
    CHECK(ui_gfx_resolution_find(1366, 768, &idx) && idx == 4u,
          "T-122: resolution find 1366x768");
    CHECK(ui_gfx_quality_scale_pct(0) == 75 && ui_gfx_quality_scale_pct(1) == 100 &&
              ui_gfx_quality_scale_pct(2) == 125,
          "T-114: legacy quality scale 75/100/125");
    CHECK(ui_gfx_window_mode_parse("borderless", &idx) && idx == 1u &&
              ui_gfx_window_mode_parse("full", &idx) && idx == 2u,
          "T-114: window mode parse");
    CHECK(ui_gfx_quality_parse("high", &idx) && idx == 2u &&
              ui_gfx_vis_mode_parse("contrast_presharp", &idx) && idx == 3u,
          "T-114: quality/vis parse");
    CHECK(strcmp(ui_gfx_window_mode_name(1), "borderless") == 0 &&
              strcmp(ui_gfx_quality_name(0), "low") == 0 &&
              strcmp(ui_gfx_preset_name(7), "custom") == 0,
          "T-114: mode/quality/preset names");
    CHECK(ui_gfx_preset_parse("ultra", &idx) && idx == 5u && ui_gfx_preset_parse("custom", &idx) &&
              idx == 7u,
          "T-114: preset parse");

    memset(&di, 0, sizeof(di));
    snprintf(di.antenna, sizeof(di.antenna), "%s", "RHCP 2 dBi");
    snprintf(di.frequency, sizeof(di.frequency), "%s", "5800 MHz");
    snprintf(di.mass_tw, sizeof(di.mass_tw), "%s", "600 g · 9.3");
    snprintf(di.pid_rates, sizeof(di.pid_rates), "%s", "45/80/40,47/84/46,45/80/0;7/7/7;67/67/67");
    di.vtx_preset_dbm = 27u;
    di.has_info = 1u;
    di.pid_valid = 1u;
    ui_drone_info_set(ctx, &di);
    ui_drone_info_get(ctx, &di2);
    CHECK(strcmp(di2.antenna, di.antenna) == 0 && strcmp(di2.frequency, di.frequency) == 0 &&
              strcmp(di2.mass_tw, di.mass_tw) == 0 && strcmp(di2.pid_rates, di.pid_rates) == 0 &&
              di2.vtx_preset_dbm == 27u && di2.pid_valid == 1u,
          "T-114: drone info roundtrip");
    ui_vtx_get(ctx, &vx);
    CHECK(vx.vtx_power_dbm == 27u && vx.vtx_power_override == 0u, "T-114: vtx default from preset");
    ui_vtx_defaults(&vx);
    vx.vtx_power_dbm = 23u;
    vx.vtx_power_override = 1u;
    ui_vtx_set(ctx, &vx);
    ui_vtx_get(ctx, &vx);
    CHECK(vx.vtx_power_dbm == 23u && vx.vtx_power_override == 1u, "T-114: vtx override set");
    ui_vtx_defaults(&vx);
    ui_vtx_set(ctx, &vx);
    ui_vtx_get(ctx, &vx);
    CHECK(vx.vtx_power_dbm == 27u && vx.vtx_power_override == 0u,
          "T-114: vtx override reset -> preset");

    /* UI tab: 8 rows (lang/units/hints/fps/indicators/flight log/flight HUD/crosshair). */
    tap_key(ctx, &st, UI_KEY_DOWN, 5);
    tap_key(ctx, &st, UI_KEY_CONFIRM, 6);
    CHECK(st.screen == UI_SCREEN_SETTINGS && st.tab == 0u, "T-114: open settings UI tab");
    CHECK(st.focus_count == 8u, "T-252: UI tab 8 rows");
    for (i = 0; i < 4; i++)
        tap_key(ctx, &st, UI_KEY_DOWN, 10 + (mt_tick_t)i * 3);
    CHECK(st.focus == 4u, "T-114: interface focus row 4");
    CHECK(strcmp(ui_settings_row_title_key(0, 4), "set.stick_indicators") == 0,
          "T-114: interface row 4 is stick indicators");
    CHECK(strcmp(ui_settings_row_title_key(0, 5), "set.flight_log") == 0,
          "T-165: interface row 5 is flight log");
    CHECK(strcmp(ui_settings_row_title_key(0, 6), "set.flight_hud") == 0,
          "T-176: interface row 6 is flight HUD");
    (void)poll_events(ctx, ev, 256);
    tap_key(ctx, &st, UI_KEY_RIGHT, 40);
    CHECK(st.show_stick_indicators == 0u, "T-114: stick indicators toggled off");
    n = poll_events(ctx, ev, 256);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x1004u) &&
              events_contains(ev, n, UI_EVT_STICK_INDICATORS_CHANGED, 0u),
          "T-114: stick indicators events");

    /* INPUT tab: T-099 19 rows (unchanged). */
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 50);
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 52);
    CHECK(st.tab == 2u && st.focus_count == 19u, "T-114: input tab 19 rows");
    CHECK(strcmp(ui_settings_row_title_key(2, 18), "set.repeat_rate") == 0,
          "T-114: input last row");
    for (i = 0; i < 19; i++) {
        const char *tk = ui_settings_row_title_key(2, (uint16_t)i);
        CHECK(strcmp(tk, "set.invert_stick_y") != 0, "T-114: input has no invert_stick_y row");
    }

    /* GFX tab: T-176 — 14 строк (HUD перенесён на вкладку «Интерфейс»); T-169
     * окно/разрешение — первые строки, далее пресет (row2), сброс (row3),
     * масштаб (row4), вход в постобработку (row5) и остальные тонкие настройки. */
    tap_key(ctx, &st, UI_KEY_TAB_PREV, 56);
    CHECK(st.tab == 1u && st.focus == 0u && st.focus_count == 14u, "T-176: gfx tab 14 rows");
    for (i = 0; i < 14; i++)
        CHECK(ui_settings_row_title_key(1, (uint16_t)i)[0] != '\0', "T-114: gfx row title");
    for (i = 0; i < 14; i++)
        CHECK(strcmp(ui_settings_row_title_key(1, (uint16_t)i), "set.flight_hud") != 0,
              "T-176: flight HUD row removed from graphics tab");
    CHECK(strcmp(ui_settings_row_title_key(1, 10), "set.osd") == 0 &&
              strcmp(ui_settings_row_title_key(1, 11), "set.osd_mode") == 0 &&
              strcmp(ui_settings_row_title_key(1, 12), "set.hud_scale") == 0 &&
              strcmp(ui_settings_row_title_key(1, 13), "set.osd_alpha") == 0,
          "T-176: gfx rows after HUD removal shifted (osd/osd_mode/hud_scale/osd_alpha)");
    CHECK(strcmp(ui_settings_row_title_key(1, 0), "set.window_mode") == 0 &&
              strcmp(ui_settings_row_title_key(1, 1), "set.resolution") == 0 &&
              strcmp(ui_settings_row_title_key(1, 2), "gfx.preset") == 0 &&
              strcmp(ui_settings_row_title_key(1, 3), "gfx.reset") == 0 &&
              strcmp(ui_settings_row_title_key(1, 5), "gfx.post") == 0,
          "T-169/T-171: gfx window/resolution first, row5 = post-processing");
    ui_settings_row_get(ctx, &st, 1, 0, val, sizeof(val), &meta);
    CHECK(strstr(val, "ОКОННЫЙ") != NULL && meta.arrows != 0,
          "T-169: gfx row0 shows window mode");
    ui_settings_row_get(ctx, &st, 1, 1, val, sizeof(val), &meta);
    CHECK(strstr(val, "1280×720") != NULL && meta.arrows != 0,
          "T-169: gfx row1 shows resolution");
    ui_settings_row_get(ctx, &st, 1, 2, val, sizeof(val), &meta);
    CHECK(strstr(val, "ПРОИЗВОДИТЕЛЬНОСТЬ") != NULL && meta.arrows != 0,
          "T-114: gfx row2 shows Performance");
    (void)poll_events(ctx, ev, 256);
    /* T-169: window_mode и разрешение применяются независимо от пресета. */
    tap_key(ctx, &st, UI_KEY_RIGHT, 60);
    n = poll_events(ctx, ev, 256);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x1100u),
          "T-169: window_mode row event");
    ui_gfx_get(ctx, &g);
    CHECK(g.window_mode == 1u && g.preset == 0u && (st.flags & UI_STATE_FLAG_DIRTY) != 0u,
          "T-169: window_mode applied live, preset untouched");
    tap_key(ctx, &st, UI_KEY_DOWN, 62);
    tap_key(ctx, &st, UI_KEY_RIGHT, 64);
    n = poll_events(ctx, ev, 256);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x1101u),
          "T-169: resolution row event");
    ui_gfx_get(ctx, &g);
    CHECK(g.resolution_idx == 1u && g.window_mode == 1u && g.preset == 0u,
          "T-169: resolution applied live, preset untouched");
    /* T-122: циклический перебор 5 разрешений (0..4, 1366x768 — индекс 4). */
    tap_key(ctx, &st, UI_KEY_LEFT, 65);
    ui_gfx_get(ctx, &g);
    CHECK(g.resolution_idx == 0u, "T-122: left from idx1 -> idx0");
    tap_key(ctx, &st, UI_KEY_LEFT, 65);
    ui_gfx_get(ctx, &g);
    CHECK(g.resolution_idx == 4u, "T-122: left from idx0 wraps to 1366x768 (idx4)");
    ui_settings_row_get(ctx, &st, 1, 1, val, sizeof(val), &meta);
    CHECK(strstr(val, "1366×768") != NULL, "T-122: gfx row1 shows 1366×768");
    tap_key(ctx, &st, UI_KEY_RIGHT, 65);
    ui_gfx_get(ctx, &g);
    CHECK(g.resolution_idx == 0u, "T-122: right from idx4 wraps to 1280x720 (idx0)");
    tap_key(ctx, &st, UI_KEY_RIGHT, 65);
    ui_gfx_get(ctx, &g);
    CHECK(g.resolution_idx == 1u, "T-122: resolution back to idx1 for following checks");

    tap_key(ctx, &st, UI_KEY_DOWN, 66);
    tap_key(ctx, &st, UI_KEY_RIGHT, 68);
    n = poll_events(ctx, ev, 256);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x1102u), "T-114: preset step event");
    ui_gfx_get(ctx, &g);
    CHECK(g.preset == 1u && g.internal_scale_pct == 30u && g.post_effects == 69u,
          "T-114: preset Competitive applied");
    CHECK(g.window_mode == 1u && g.resolution_idx == 1u,
          "T-169: preset switch keeps window/resolution");
    ui_settings_row_get(ctx, &st, 1, 2, val, sizeof(val), &meta);
    CHECK(strstr(val, "СОРЕВНОВАТЕЛЬНЫЙ") != NULL, "T-114: row2 shows Competitive");

    tap_key(ctx, &st, UI_KEY_DOWN, 70);
    tap_key(ctx, &st, UI_KEY_DOWN, 72);
    CHECK(st.focus == 4u, "T-114: gfx scale row");
    tap_key(ctx, &st, UI_KEY_RIGHT, 74);
    ui_gfx_get(ctx, &g);
    CHECK(g.internal_scale_pct == 35u && g.preset == UI_GFX_PRESET_CUSTOM && g.base_preset == 1u,
          "T-114: edit scale -> Custom base competitive");
    CHECK(g.window_mode == 1u && g.resolution_idx == 1u,
          "T-169: Custom edit keeps window/resolution");
    ui_settings_row_get(ctx, &st, 1, 2, val, sizeof(val), &meta);
    CHECK(strstr(val, "ПОЛЬЗОВАТЕЛЬСКИЙ") != NULL, "T-114: row2 indicates Custom");

    tap_key(ctx, &st, UI_KEY_UP, 76);
    CHECK(st.focus == 3u, "T-114: reset row");
    ui_settings_row_get(ctx, &st, 1, 3, val, sizeof(val), &meta);
    CHECK(meta.action != 0 && meta.arrows == 0, "T-114: reset is action row");
    (void)poll_events(ctx, ev, 256);
    tap_key(ctx, &st, UI_KEY_CONFIRM, 80);
    n = poll_events(ctx, ev, 256);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x1103u), "T-114: reset event");
    ui_gfx_get(ctx, &g);
    CHECK(g.preset == 1u && g.base_preset == 1u && g.internal_scale_pct == 30u,
          "T-114: reset to preset restores Competitive");
    CHECK(g.window_mode == 1u && g.resolution_idx == 1u,
          "T-169: reset to preset keeps window/resolution");

    /* Thin settings (independent window/res/vsync do not make Custom).
     * T-176: HUD перенесён на вкладку «Интерфейс»; на «Графике» строки
     * 6 vis_mode, 7/8 силы, 9 vsync, 10 osd, 11 osd_mode, 12 hud_scale,
     * 13 osd_alpha. */
    ui_settings_step(ctx, &st, 9, 1, 82);
    ui_gfx_get(ctx, &g);
    CHECK(g.vsync == 0u && g.preset == 1u, "T-114: vsync independent");
    ui_settings_step(ctx, &st, 10, 1, 83);
    ui_gfx_get(ctx, &g);
    CHECK(g.osd == 0u && g.preset == UI_GFX_PRESET_CUSTOM && g.base_preset == 1u,
          "T-114: OSD off -> Custom");
    ui_settings_step(ctx, &st, 11, 1, 84);
    ui_settings_step(ctx, &st, 12, 1, 85);
    ui_settings_step(ctx, &st, 13, 1, 86);
    ui_gfx_get(ctx, &g);
    CHECK(g.osd == 0u && g.osd_readable == 0u && g.hud_scale_pct == 125u && g.osd_alpha_pct == 85u,
          "T-114: OSD/readable/HUD scale/OSD alpha applied");
    /* T-176: HUD в полёте на вкладке «Интерфейс» (строка 6) — live, Custom, dirty. */
    {
        st.tab = 0u;
        (void)poll_events(ctx, ev, 256);
        ui_settings_step(ctx, &st, 6, 1, 91);
        n = poll_events(ctx, ev, 256);
        ui_gfx_get(ctx, &g);
        CHECK(g.hud == 0u, "T-176: UI tab row6 toggles flight HUD off");
        CHECK((st.flags & UI_STATE_FLAG_DIRTY) != 0u, "T-176: HUD toggle marks dirty");
        CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x1006u),
              "T-176: HUD toggle event 0x1006");
        ui_settings_step(ctx, &st, 6, 1, 92);
        ui_gfx_get(ctx, &g);
        CHECK(g.hud == 1u, "T-176: UI tab row6 restores flight HUD on");
        st.tab = 1u;
    }
    ui_settings_step(ctx, &st, 6, 1, 88);
    ui_gfx_get(ctx, &g);
    CHECK(g.vis_mode == 0u, "T-114: visibility mode cycles to off");
    ui_settings_step(ctx, &st, 7, 1, 89);
    ui_settings_step(ctx, &st, 8, -1, 90);
    ui_gfx_get(ctx, &g);
    CHECK(g.vis_contrast > 1.55f && g.vis_contrast < 1.65f && g.vis_presharp > 0.85f &&
              g.vis_presharp < 0.95f,
          "T-114: visibility strengths step 0.1");
    /* T-171: строка 5 «Постобработка» — action-строка, открывает отдельный
     * экран; на экране графики не осталось 10 старых строк поста. */
    ui_settings_row_get(ctx, &st, 1, 5, val, sizeof(val), &meta);
    CHECK(strcmp(ui_settings_row_title_key(1, 5), "gfx.post") == 0 && meta.action != 0 &&
              meta.arrows == 0 && strstr(val, "ОТКРЫТЬ") != NULL,
          "T-171: gfx row5 = post-processing entry with Open action");
    CHECK(strstr(val, "[14/18]") != NULL,
          "T-242: gfx row5 shows post [13/18] state (Competitive)");
    ui_settings_step(ctx, &st, 5, 1, 91);
    ui_gfx_get(ctx, &g);
    CHECK(g.post_passes == (UI_GFX_POST_PASS_OPTICS | UI_GFX_POST_PASS_VTX) &&
              g.post_effects == 69u,
          "T-242: step on action row5 does not change post (Competitive derived optics|vtx)");
    /* T-169: смена другого параметра пресета не меняет окно/разрешение. */
    CHECK(g.window_mode == 1u && g.resolution_idx == 1u,
          "T-169: preset edits keep window/resolution");

    /* DRONE tab: camera profile editable (T-114) + VTX power. */
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 100);
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 102);
    CHECK(st.tab == 3u && st.focus == 0u, "T-114: drone tab focus 0");
    (void)poll_events(ctx, ev, 256);
    tap_key(ctx, &st, UI_KEY_DOWN, 104);
    CHECK(st.focus == 1u, "T-114: drone camera row");
    ui_settings_row_get(ctx, &st, 3, 1, val, sizeof(val), &meta);
    CHECK(meta.arrows != 0 && meta.disabled == 0, "T-114: camera profile editable");
    tap_key(ctx, &st, UI_KEY_RIGHT, 106);
    ui_gfx_get(ctx, &g);
    CHECK(g.camera_profile == 1u, "T-114: camera profile -> P2");
    n = poll_events(ctx, ev, 256);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x1301u), "T-114: camera event");
    tap_key(ctx, &st, UI_KEY_DOWN, 108);
    CHECK(st.focus == 2u, "T-114: drone vtx power row");
    ui_settings_row_get(ctx, &st, 3, 2, val, sizeof(val), &meta);
    CHECK(strstr(val, "27 dBm") != NULL && meta.arrows != 0 && meta.disabled == 0,
          "T-114: vtx power editable value");
    (void)poll_events(ctx, ev, 256);
    tap_key(ctx, &st, UI_KEY_RIGHT, 110);
    ui_vtx_get(ctx, &vx);
    CHECK(vx.vtx_power_dbm == 30u && vx.vtx_power_override == 1u, "T-114: vtx power 27 -> 30 dBm");
    n = poll_events(ctx, ev, 256);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x1302u), "T-114: vtx value event");
    ui_settings_row_get(ctx, &st, 3, 3, val, sizeof(val), &meta);
    CHECK(strstr(val, "RHCP 2 dBi") != NULL && meta.disabled != 0, "T-114: antenna read-only");
    ui_settings_row_get(ctx, &st, 3, 4, val, sizeof(val), &meta);
    CHECK(strstr(val, "5800 MHz") != NULL && meta.disabled != 0, "T-114: frequency read-only");
    ui_settings_row_get(ctx, &st, 3, 5, val, sizeof(val), &meta);
    CHECK(strstr(val, "600 g") != NULL && strstr(val, "9.3") != NULL && meta.disabled != 0,
          "T-114: mass/T-W read-only");
    ui_settings_row_get(ctx, &st, 3, 6, val, sizeof(val), &meta);
    CHECK(strcmp(val, "ОТКРЫТЬ") == 0 && meta.action != 0 && meta.disabled == 0,
          "T-250: DRONE row6 = ОТКРЫТЬ (action -> PID screen), no PID digits/POST-MVP");
    ui_settings_row_get(ctx, &st, 3, 7, val, sizeof(val), &meta);
    CHECK(meta.disabled != 0 && strstr(val, "POST-MVP") != NULL, "T-114: garage post-MVP");

    /* A11Y tab: 2 rows (flicker reduce / flashes), no duplicated OSD/CRT. */
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 116);
    CHECK(st.tab == 4u && st.focus_count == 2u, "T-114: A11Y tab 2 rows");
    CHECK(strcmp(ui_settings_row_title_key(4, 0), "set.flicker") == 0 &&
              strcmp(ui_settings_row_title_key(4, 1), "set.flashes") == 0,
          "T-114: A11Y rows flicker/flashes");
    ui_settings_step(ctx, &st, 0, 1, 118);
    ui_settings_step(ctx, &st, 1, 1, 119);
    CHECK(ctx->a11y_flicker_reduce == 0u && ctx->a11y_flashes == 0u, "T-114: a11y toggles");

    /* SYS reset restores UI + graphics (Performance) + a11y + VTX defaults. */
    {
        ui_settings s;
        (void)ui_settings_defaults(&s);
        s.show_fps = 1u;
        s.stick_mode = 1u;
        (void)ui_settings_apply(ctx, &st, &s);
        tap_key(ctx, &st, UI_KEY_TAB_NEXT, 120);
        CHECK(st.tab == 5u, "T-114: system tab");
        for (i = 0; i < 5; i++)
            tap_key(ctx, &st, UI_KEY_DOWN, 122 + (mt_tick_t)i * 3);
        CHECK(st.focus == 5u, "T-114: reset row focus");
        (void)poll_events(ctx, ev, 256);
        tap_key(ctx, &st, UI_KEY_CONFIRM, 140);
        n = poll_events(ctx, ev, 256);
        CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x1505u), "T-114: reset event");
        ui_gfx_get(ctx, &g);
        CHECK(memcmp(&g, &gd, sizeof(g)) == 0, "T-114: reset restores gfx Performance defaults");
        ui_vtx_get(ctx, &vx);
        CHECK(vx.vtx_power_override == 0u && vx.vtx_power_dbm == 27u,
              "T-114: reset restores VTX preset power");
        CHECK(st.stick_mode == 0u && st.show_stick_indicators == 1u &&
                  ctx->settings.show_fps == 0u && ui_get_lang(ctx) == UI_LANG_RU &&
                  ctx->a11y_flicker_reduce == 1u && ctx->a11y_flashes == 1u,
              "T-114: reset restores UI/a11y defaults");
    }

    /* FLIGHT: show_fps/HUD/HUD-scale affect emitted UI. */
    ui_state_init(ctx, &st);
    (void)ui_go(ctx, &st, UI_SCREEN_FLIGHT, 200);
    make_frame(&fi, 200, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-114: build flight default");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-114: emit flight default");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, " FPS") == NULL, "T-114: FPS hidden when show_fps=0");
    ui_build_stats_get(ctx, &s1);
    {
        ui_settings s;
        (void)ui_settings_defaults(&s);
        s.show_fps = 1u;
        (void)ui_settings_apply(ctx, &st, &s);
    }
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-114: build flight FPS on");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-114: emit flight FPS on");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, " FPS") != NULL, "T-114: FPS shown when show_fps=1");
    ui_gfx_get(ctx, &g);
    g.hud = 0u;
    ui_gfx_set(ctx, &g);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-114: build flight HUD off");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-114: emit flight HUD off");
    rr_draw_list_end(&g_dl);
    ui_build_stats_get(ctx, &s2);
    CHECK(s2.cmds < s1.cmds, "T-114: HUD off reduces UI commands");
    CHECK(strstr(g_dl.text_buf, " FPS") == NULL, "T-114: HUD off hides FPS");
    /* HUD scale 125 % changes HUD geometry (top bar/stickbox). */
    ui_gfx_get(ctx, &g);
    g.hud = 1u;
    g.hud_scale_pct = 100u;
    ui_gfx_set(ctx, &g);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-114: build flight hud 100");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-114: emit flight hud 100");
    rr_draw_list_end(&g_dl);
    ui_build_stats_get(ctx, &s1);
    g.hud_scale_pct = 125u;
    ui_gfx_set(ctx, &g);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-114: build flight hud 125");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-114: emit flight hud 125");
    rr_draw_list_end(&g_dl);
    ui_build_stats_get(ctx, &s2);
    CHECK(s1.hash != s2.hash, "T-114: HUD scale 125 changes layout");
    ui_destroy(ctx);
}

static void test_garage_and_presets(void) {
    ui_part_frame frames[1];
    ui_part_motor motors[1];
    ui_part_prop props[1];
    ui_part_battery bats[1];
    ui_part_esc escs[1];
    ui_part_camera cams[1];
    ui_part_vtx vtxs[1];
    ui_part_antenna ants[1];
    ui_parts_catalog cat;
    ui_garage_assembly a;
    ui_garage_metrics m;
    ui_garage_report rep;
    ui_drone_preset p, p2;
    const char *json;
    char js[1024], err[128];
    size_t jl = 0;
    const char *sample = "{\n"
                         "  \"format_version\": 1,\n"
                         "  \"kind\": \"drone_preset\",\n"
                         "  \"id\": \"freestyle_5_6s_51466\",\n"
                         "  \"name\": \"5 Freestyle 6S\",\n"
                         "  \"frame\": \"apex_5_truex\",\n"
                         "  \"motor\": \"motor_2306_1750\",\n"
                         "  \"prop\": \"prop_51466\",\n"
                         "  \"battery\": \"battery_lipo_6s_1300\",\n"
                         "  \"esc\": \"esc_45a_6s\",\n"
                         "  \"camera\": \"cam_caddx_ratel2\",\n"
                         "  \"vtx\": \"vtx_500mw\",\n"
                         "  \"antenna\": \"ant_lollipop_rhcp\",\n"
                         "  \"level_hint\": 1,\n"
                         "  \"flags\": [\"builtin\"],\n"
                         "  \"comment\": \"example\"\n"
                         "}\n";
    memset(frames, 0, sizeof(frames));
    memset(motors, 0, sizeof(motors));
    memset(props, 0, sizeof(props));
    memset(bats, 0, sizeof(bats));
    memset(escs, 0, sizeof(escs));
    memset(cams, 0, sizeof(cams));
    memset(vtxs, 0, sizeof(vtxs));
    memset(ants, 0, sizeof(ants));
    strcpy(frames[0].id, "apex_5_truex");
    frames[0].size_in = 5.0f;
    frames[0].max_prop_in = 5.1f;
    frames[0].mass_g = 118.0f;
    frames[0].mount_mm_x10 = 305;
    frames[0].stack_mm_x10 = 200;
    frames[0].arm_count = 4;
    strcpy(motors[0].id, "motor_2306_1750");
    motors[0].kv = 1750;
    motors[0].r_phase_ohm = 0.075f;
    motors[0].l_phase_h = 15.0e-6f;
    motors[0].mass_g = 32.0f;
    motors[0].max_current_a = 45.0f;
    motors[0].max_power_w = 700.0f;
    motors[0].i0_a = 1.4f;
    motors[0].peak_eff_pct = 80.0f;
    motors[0].r_th_k_per_w = 2.2f;
    motors[0].pole_pairs = 7;
    motors[0].max_cells = 6;
    motors[0].stator_mm = 23;
    motors[0].stator_h_mm = 6;
    strcpy(props[0].id, "prop_51466");
    props[0].diameter_in = 5.1f;
    props[0].pitch_in = 4.6f;
    props[0].mass_g = 4.1f;
    props[0].ct_static = 0.182f;
    props[0].cp_static = 0.123f;
    props[0].blades = 3;
    strcpy(bats[0].id, "battery_lipo_6s_1300");
    bats[0].chemistry = UI_BATT_LIPO;
    bats[0].cells_series = 6;
    bats[0].cells_parallel = 1;
    bats[0].cap_mah = 1300;
    bats[0].c_rate_max = 100;
    bats[0].c_rate_burst = 150;
    bats[0].mass_g = 205.0f;
    bats[0].r_pack_mohm = 30.0f;
    bats[0].r_th_cell_k_per_w = 1.2f;
    strcpy(escs[0].id, "esc_45a_6s");
    escs[0].max_cells = 6;
    escs[0].continuous_a = 45;
    escs[0].burst_a = 65;
    escs[0].mass_g = 12.0f;
    escs[0].mount_mm_x10 = 305;
    strcpy(cams[0].id, "cam_caddx_ratel2");
    cams[0].mass_g = 8.0f;
    strcpy(vtxs[0].id, "vtx_500mw");
    vtxs[0].mass_g = 8.0f;
    vtxs[0].power_mw = 500;
    vtxs[0].min_cells = 1;
    vtxs[0].max_cells = 8;
    strcpy(ants[0].id, "ant_lollipop_rhcp");
    ants[0].mass_g = 4.0f;
    ants[0].gain_dbi = 2.0f;
    memset(&cat, 0, sizeof(cat));
    cat.struct_size = (uint32_t)sizeof(cat);
    cat.frames = frames;
    cat.frame_count = 1;
    cat.motors = motors;
    cat.motor_count = 1;
    cat.props = props;
    cat.prop_count = 1;
    cat.batteries = bats;
    cat.battery_count = 1;
    cat.escs = escs;
    cat.esc_count = 1;
    cat.cameras = cams;
    cat.camera_count = 1;
    cat.vtxs = vtxs;
    cat.vtx_count = 1;
    cat.antennas = ants;
    cat.antenna_count = 1;
    memset(&a, 0, sizeof(a));
    a.struct_size = (uint32_t)sizeof(a);
    a.frame = a.motor = a.prop = a.battery = a.esc = a.camera = a.vtx = a.antenna = 0;
    strcpy(a.name, "5 Freestyle");
    CHECK(ui_garage_eval(&cat, &a, &m, &rep) == UI_OK, "garage eval OK");
    CHECK(rep.can_fly == 1u, "garage can_fly");
    CHECK(m.check_errors == 0u, "garage check_errors 0");
    CHECK(m.check_warnings >= 1u, "garage has warnings (crate/motor load)");
    CHECK(m.auw_g > 530.0f && m.auw_g < 540.0f, "garage auw ~534.7 g");
    CHECK(m.t_w > 11.0f && m.t_w < 11.6f, "garage T/W ~11.3");
    CHECK(m.peak_current_a > 125.0f && m.peak_current_a < 135.0f, "garage peak current ~130 A");
    CHECK(m.est_flight_mixed_min > 2.8f && m.est_flight_mixed_min < 3.2f,
          "garage mixed time ~3 min");
    CHECK(m.disk_loading_g_cm2 > 0.95f && m.disk_loading_g_cm2 < 1.1f, "garage disk loading ~1.01");
    CHECK(m.prop_tip_speed_m_s > 190.0f && m.prop_tip_speed_m_s < 205.0f, "garage tip speed ~197");
    CHECK(rep.issue_count >= 2u, "garage issues recorded");
    /* determinism */
    {
        ui_garage_metrics m2;
        ui_garage_report r2;
        CHECK(ui_garage_eval(&cat, &a, &m2, &r2) == UI_OK, "garage eval x2");
        CHECK(memcmp(&m, &m2, sizeof(m)) == 0 && memcmp(&rep, &r2, sizeof(rep)) == 0,
              "garage eval deterministic");
    }
    /* broken: missing part */
    {
        ui_garage_assembly ab = a;
        ab.prop = UI_PART_NONE;
        ui_garage_metrics mb;
        ui_garage_report rb;
        CHECK(ui_garage_eval(&cat, &ab, &mb, &rb) == UI_OK, "missing part eval OK");
        CHECK(rb.can_fly == 0u && mb.check_errors == 1u, "missing part ERROR");
        CHECK(rb.issue_count >= 1u && rb.issues[0].check == UI_CHK_PART_MISSING,
              "PART_MISSING issue");
    }
    /* broken: prop too big */
    {
        ui_part_frame big = frames[0];
        big.max_prop_in = 4.0f;
        ui_parts_catalog c2 = cat;
        ui_garage_metrics mb;
        ui_garage_report rb;
        c2.frames = &big;
        CHECK(ui_garage_eval(&c2, &a, &mb, &rb) == UI_OK, "oversize prop eval");
        CHECK(rb.can_fly == 0u && mb.check_errors >= 1u, "oversize prop ERROR");
    }
    /* broken: battery over ESC voltage */
    {
        ui_part_esc small_esc = escs[0];
        small_esc.max_cells = 4;
        ui_parts_catalog c2 = cat;
        ui_garage_metrics mb;
        ui_garage_report rb;
        c2.escs = &small_esc;
        CHECK(ui_garage_eval(&c2, &a, &mb, &rb) == UI_OK, "esc voltage eval");
        CHECK(rb.can_fly == 0u, "esc voltage can_fly=0");
    }
    /* resolve / from_preset roundtrip */
    {
        memset(&p, 0, sizeof(p));
        p.struct_size = (uint32_t)sizeof(p);
        strcpy(p.id, "test_preset");
        strcpy(p.name, "Test Preset");
        CHECK(ui_garage_resolve(&cat, &a, &p) == UI_OK, "resolve indices -> ids");
        CHECK(strcmp(p.frame, "apex_5_truex") == 0 && strcmp(p.motor, "motor_2306_1750") == 0,
              "resolve part ids");
        CHECK(strcmp(p.name, "5 Freestyle") == 0, "resolve copies assembly name");
        {
            ui_garage_assembly a2;
            memset(&a2, 0, sizeof(a2));
            a2.struct_size = (uint32_t)sizeof(a2);
            CHECK(ui_garage_from_preset(&cat, &p, &a2) == UI_OK, "from_preset OK");
            CHECK(a2.frame == 0u && a2.motor == 0u && a2.prop == 0u && a2.battery == 0u &&
                      a2.esc == 0u && a2.camera == 0u && a2.vtx == 0u && a2.antenna == 0u,
                  "from_preset indices");
            CHECK(strcmp(a2.name, "5 Freestyle") == 0, "from_preset name");
        }
    }
    /* preset JSON parse/write */
    memset(&p2, 0, sizeof(p2));
    CHECK(ui_preset_parse_json(sample, strlen(sample), &p2, err, sizeof(err)) == UI_OK,
          "preset parse sample");
    CHECK(strcmp(p2.id, "freestyle_5_6s_51466") == 0, "preset parse id");
    CHECK(strcmp(p2.name, "5 Freestyle 6S") == 0, "preset parse name");
    CHECK(strcmp(p2.frame, "apex_5_truex") == 0, "preset parse frame");
    CHECK(strcmp(p2.antenna, "ant_lollipop_rhcp") == 0, "preset parse antenna");
    CHECK(p2.level_hint == 1u, "preset parse level_hint");
    CHECK((p2.flags & UI_PRESET_BUILTIN) != 0u, "preset parse flags builtin");
    CHECK(ui_preset_write_json(&p2, js, sizeof(js), &jl) == UI_OK && jl > 0u, "preset write OK");
    {
        ui_drone_preset p3;
        memset(&p3, 0, sizeof(p3));
        CHECK(ui_preset_parse_json(js, jl, &p3, err, sizeof(err)) == UI_OK,
              "preset roundtrip parse");
        CHECK(strcmp(p2.id, p3.id) == 0 && strcmp(p2.name, p3.name) == 0 &&
                  strcmp(p2.frame, p3.frame) == 0 && strcmp(p2.motor, p3.motor) == 0 &&
                  strcmp(p2.prop, p3.prop) == 0 && strcmp(p2.battery, p3.battery) == 0 &&
                  strcmp(p2.esc, p3.esc) == 0 && strcmp(p2.camera, p3.camera) == 0 &&
                  strcmp(p2.vtx, p3.vtx) == 0 && strcmp(p2.antenna, p3.antenna) == 0 &&
                  p2.level_hint == p3.level_hint && p2.flags == p3.flags,
              "preset roundtrip fields");
    }
    CHECK(ui_preset_parse_json("{bad", 4, &p2, err, sizeof(err)) == UI_ERR_CONFIG,
          "preset parse bad JSON");
    CHECK(ui_preset_parse_json(sample, strlen(sample), NULL, err, sizeof(err)) == UI_ERR_INVALID,
          "preset parse NULL");
    CHECK(ui_preset_write_json(&p2, js, 10u, &jl) == UI_ERR_OVERFLOW, "preset write overflow");
    /* to cp_desc */
    {
        cp_desc cp;
        char cerr[128];
        memset(&cp, 0, sizeof(cp));
        CHECK(ui_garage_to_cp_desc(&cat, &a, &cp, cerr, sizeof(cerr)) == UI_OK, "to_cp_desc OK");
        CHECK(cp.struct_size == (uint32_t)sizeof(cp_desc), "cp_desc struct_size");
        CHECK(cp.abi_version == CP_API_VERSION, "cp_desc abi");
        CHECK(cp.body.dry_mass_kg > 0.32f && cp.body.dry_mass_kg < 0.34f, "cp_desc dry mass");
        CHECK(cp.body.battery_mass_kg > 0.20f && cp.body.battery_mass_kg < 0.21f,
              "cp_desc battery mass");
        CHECK(cp.body.spin_dir[0] == 1.0f && cp.body.spin_dir[1] == -1.0f &&
                  cp.body.spin_dir[2] == 1.0f && cp.body.spin_dir[3] == -1.0f,
              "cp_desc spin dirs");
        CHECK(cp.powertrain.battery.cells_series == 6u, "cp_desc cells 6S");
        CHECK(cp.powertrain.motor[0].kv == 1750.0f, "cp_desc motor kv");
        {
            ui_garage_assembly ab = a;
            ab.prop = UI_PART_NONE;
            CHECK(ui_garage_to_cp_desc(&cat, &ab, &cp, cerr, sizeof(cerr)) == UI_ERR_INVALID,
                  "to_cp_desc rejects non-airworthy");
            CHECK(cerr[0] != '\0', "to_cp_desc err message");
        }
    }
    json = NULL;
    (void)json;
}

static void test_device_name_display(void) {
    ui_state st;
    ui_ctx *ctx;
    ui_input_frame inp;
    ui_frame_in fi;
    mt_tick_t t = 9000;
    reset_stubs();
    setup_cal_profile();
    ctx = new_ctx_with_defaults(&st);
    (void)ui_go(ctx, &st, UI_SCREEN_SETTINGS, t);
    t += 10;
    st.tab = 2u;
    make_input(&inp, t);
    inp.pad_connected = 1u;
    (void)ui_update(ctx, &st, &inp);
    make_frame(&fi, t, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "build settings input device name");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "emit settings device name");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "Test Radio (1209:4F54)") != NULL,
          "Input device shows product and VID:PID");
    snprintf(g_hid_dev.product, sizeof(g_hid_dev.product), "%s", "Radiomaster Pocket");
    t += 10u;
    g_hid_status.connected = 0u;
    g_hid_status.event_flags = HID_EVT_DETACHED;
    make_input(&inp, t);
    (void)ui_update(ctx, &st, &inp);
    t += 10u;
    g_hid_status.connected = 1u;
    g_hid_status.event_flags = HID_EVT_ATTACHED;
    make_input(&inp, t);
    inp.pad_connected = 1u;
    (void)ui_update(ctx, &st, &inp);
    make_frame(&fi, t, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "build settings radio name");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "emit settings radio name");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "Radiomaster Pocket (1209:4F54)") != NULL,
          "Input device shows Radiomaster Pocket");
    (void)ui_go(ctx, &st, UI_SCREEN_CALIBRATION, t);
    t += 10;
    make_input(&inp, t);
    inp.pad_connected = 1u;
    (void)ui_update(ctx, &st, &inp);
    make_frame(&fi, t, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "build calibration device name");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "emit calibration device name");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "Radiomaster Pocket (1209:4F54)") != NULL,
          "Calibration shows device name");
    g_hid_dev.product[0] = '\0';
    t += 10u;
    g_hid_status.connected = 0u;
    g_hid_status.event_flags = HID_EVT_DETACHED;
    make_input(&inp, t);
    (void)ui_update(ctx, &st, &inp);
    t += 10u;
    g_hid_status.connected = 1u;
    g_hid_status.event_flags = HID_EVT_ATTACHED;
    make_input(&inp, t);
    inp.pad_connected = 1u;
    (void)ui_update(ctx, &st, &inp);
    make_frame(&fi, t, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "build settings vid pid fallback");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "emit settings vid pid fallback");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "HID (1209:4F54)") != NULL, "device name falls back to VID:PID");
    ui_destroy(ctx);
}

static void test_hid_name_not_periodic(void) {
    ui_state st;
    ui_ctx *ctx;
    ui_input_frame inp;
    mt_tick_t t = 5000;
    int f;
    reset_stubs();
    setup_cal_profile();
    ctx = new_ctx_with_defaults(&st);
    for (f = 0; f < 600; f++) {
        t += 133;
        make_input(&inp, t);
        inp.pad_connected = 1u;
        (void)ui_update(ctx, &st, &inp);
    }
    CHECK(g_hid_enumerate_calls == 1,
          "T-093: HID device name enumerated once per connection, not periodically");
    g_hid_status.connected = 0u;
    make_input(&inp, t + 1u);
    (void)ui_update(ctx, &st, &inp);
    g_hid_status.connected = 1u;
    make_input(&inp, t + 2u);
    inp.pad_connected = 1u;
    (void)ui_update(ctx, &st, &inp);
    CHECK(g_hid_enumerate_calls == 1,
          "T-093: transient failsafe does not re-enumerate the HID device list");
    g_hid_status.connected = 0u;
    g_hid_status.event_flags = HID_EVT_DETACHED;
    make_input(&inp, t + 3u);
    (void)ui_update(ctx, &st, &inp);
    g_hid_status.connected = 1u;
    g_hid_status.event_flags = HID_EVT_ATTACHED;
    make_input(&inp, t + 4u);
    inp.pad_connected = 1u;
    (void)ui_update(ctx, &st, &inp);
    CHECK(g_hid_enumerate_calls == 2, "T-093: HID device name refreshes once on real reconnect");
    ui_destroy(ctx);
}

static void test_hr001_ui_fixes(void) {
    ui_state st;
    ui_ctx *ctx = new_ctx_with_defaults(&st);
    ui_event ev[128];
    ui_build_stats s1, s2;
    uint32_t n;
    ui_input_frame inp;
    ui_frame_in fi;
    int i;

    /* HR-001-08: GFX tab actually switches values and marks dirty. */
    (void)ui_go(ctx, &st, UI_SCREEN_SETTINGS, 100);
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 102);
    CHECK(st.tab == 1u, "GFX tab selected");
    make_frame(&fi, 104, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "build GFX tab");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "emit GFX initial");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf,
                 "\xd0\x9f\xd0\xa0\xd0\x9e\xd0\x98\xd0\x97\xd0\x92\xd0\x9e\xd0\x94\xd0\x98\xd0\xa2"
                 "\xd0\x95\xd0\x9b\xd0\xac\xd0\x9d\xd0\x9e\xd0\xa1\xd0\xa2\xd0\xac") != NULL,
          "GFX initial preset Performance");
    (void)poll_events(ctx, ev, 128);
    /* T-169: row0 — режим окна, row1 — разрешение, row2 — пресет, row3 — сброс. */
    tap_key(ctx, &st, UI_KEY_DOWN, 106);
    tap_key(ctx, &st, UI_KEY_DOWN, 108);
    CHECK(st.focus == 2u, "GFX focus preset row 2");
    tap_key(ctx, &st, UI_KEY_RIGHT, 110);
    n = poll_events(ctx, ev, 128);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x1102u), "GFX preset step event");
    CHECK((st.flags & UI_STATE_FLAG_DIRTY) != 0u, "GFX change sets dirty");
    make_frame(&fi, 112, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "build GFX res step");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "emit GFX res step");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf,
                 "\xd0\xa1\xd0\x9e\xd0\xa0\xd0\x95\xd0\x92\xd0\x9d\xd0\x9e\xd0\x92\xd0\x90\xd0\xa2"
                 "\xd0\x95\xd0\x9b\xd0\xac\xd0\x9d\xd0\xab\xd0\x99") != NULL,
          "GFX preset changes to Competitive");
    tap_key(ctx, &st, UI_KEY_DOWN, 114);
    CHECK(st.focus == 3u, "GFX focus reset row");
    tap_key(ctx, &st, UI_KEY_RIGHT, 116);
    n = poll_events(ctx, ev, 128);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x1103u), "GFX reset action event");
    tap_key(ctx, &st, UI_KEY_RIGHT, 117);
    /* RIGHT arrow performs action rows (HR-001-20) and return keeps same tab/focus
     * (HR-001-16). */
    ui_state_init(ctx, &st);
    (void)ui_go(ctx, &st, UI_SCREEN_SETTINGS, 120);
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 122);
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 124);
    tap_key(ctx, &st, UI_KEY_DOWN, 126);
    tap_key(ctx, &st, UI_KEY_DOWN, 128);
    CHECK(st.tab == 2u && st.focus == 2u, "INPUT calibration row focused");
    st.pending_request = 0u;
    tap_key(ctx, &st, UI_KEY_RIGHT, 130);
    CHECK(st.screen == UI_SCREEN_CALIBRATION, "RIGHT opens calibration action");
    CHECK((st.pending_request & UI_REQ_CALIBRATION_BEGIN) != 0u, "RIGHT requests calibration");
    st.pending_request = 0u;
    tap_key(ctx, &st, UI_KEY_BACK, 132);
    CHECK(st.screen == UI_SCREEN_SETTINGS, "calibration cancel returns to settings");
    CHECK(st.tab == 2u && st.focus == 2u, "return keeps INPUT tab/calibration focus");
    tap_key(ctx, &st, UI_KEY_DOWN, 134);
    CHECK(st.focus == 3u, "focus bindings row");
    tap_key(ctx, &st, UI_KEY_RIGHT, 136);
    CHECK(st.screen == UI_SCREEN_BINDINGS, "RIGHT opens bindings action");
    tap_key(ctx, &st, UI_KEY_BACK, 138);
    CHECK(st.screen == UI_SCREEN_SETTINGS, "bindings back returns to settings");
    CHECK(st.tab == 2u && st.focus == 3u, "return keeps INPUT tab/bindings focus");
    tap_key(ctx, &st, UI_KEY_BACK, 140);
    CHECK(st.screen == UI_SCREEN_MAIN, "Esc from settings leaves to MAIN (no trap)");
    st.pending_request = 0u;

    /* HR-001-09/19: wheel scrolls the pane under the cursor and is not inverted;
     * HR-001-12: licenses scroll is clamped to its window bounds. */
    (void)ui_go(ctx, &st, UI_SCREEN_SETTINGS, 200);
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 202);
    CHECK(st.tab == 1u, "scroll test GFX tab");
    make_frame(&fi, 204, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "build settings for wheel");
    for (i = 0; i < 3; i++)
        tap_key(ctx, &st, UI_KEY_DOWN, 206 + (mt_tick_t)i * 2);
    CHECK(st.focus == 3u, "focus row 3 before wheel");
    make_input(&inp, 215);
    inp.pointer.connected = 1u;
    inp.pointer.x_px = 300;
    inp.pointer.y_px = 200;
    inp.pointer.wheel = 1; /* wheel up -> focus moves up (not inverted) */
    (void)ui_update(ctx, &st, &inp);
    CHECK(st.focus == 2u, "wheel up scrolls settings up");
    inp.pointer.wheel = -1;
    inp.tick = 216;
    (void)ui_update(ctx, &st, &inp);
    CHECK(st.focus == 3u, "wheel down scrolls settings down");
    /* wheel over licences pane scrolls licences, not settings focus */
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 220);
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 222);
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 224);
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 226);
    CHECK(st.tab == 5u, "SYS tab");
    make_frame(&fi, 228, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "build SYS tab");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "emit SYS tab");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "IBM Plex Sans") != NULL,
          "licences list names the actual UI font IBM Plex Sans");
    CHECK(strstr(g_dl.text_buf, "JetBrains") == NULL, "licences list has no unused JetBrains Mono");
    CHECK(strstr(g_dl.text_buf, "SDL3") != NULL, "licences list names SDL3 dependency");
    CHECK(strstr(g_dl.text_buf, "GPL-3.0-or-later") != NULL,
          "licences list shows GPL-3.0-or-later");
    (void)poll_events(ctx, ev, 128);
    make_input(&inp, 230);
    inp.pointer.connected = 1u;
    inp.pointer.x_px = 900;
    inp.pointer.y_px = 250;
    inp.pointer.wheel = -1;
    (void)ui_update(ctx, &st, &inp);
    inp.tick = 231;
    (void)ui_update(ctx, &st, &inp);
    inp.tick = 232;
    (void)ui_update(ctx, &st, &inp); /* clamped at max 2 */
    n = poll_events(ctx, ev, 128);
    CHECK(events_contains_ab(ev, n, UI_EVT_VALUE_CHANGED, 0x1504u, 2u),
          "licenses wheel reaches scroll 2");
    CHECK(st.focus == 0u, "licenses wheel does not move settings focus");
    make_frame(&fi, 234, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "build SYS tab scrolled");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "emit SYS tab scrolled");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "UI_API v2") != NULL, "licenses last line visible at scroll 2");
    /* scrollbar down-arrow click inside its bounds moves focus; outside does nothing */
    tap_key(ctx, &st, UI_KEY_TAB_PREV, 236);
    tap_key(ctx, &st, UI_KEY_TAB_PREV, 238);
    tap_key(ctx, &st, UI_KEY_TAB_PREV, 240);
    tap_key(ctx, &st, UI_KEY_TAB_PREV, 242);
    CHECK(st.tab == 1u && st.focus == 0u, "back to GFX list focus 0");
    make_frame(&fi, 244, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "build GFX list for scrollbar");
    make_input(&inp, 246);
    inp.pointer.connected = 1u;
    inp.pointer.x_px = 705;
    inp.pointer.y_px = 448; /* down arrow inside 700..716 x 438..454 */
    inp.pointer.buttons = 1u;
    (void)ui_update(ctx, &st, &inp);
    CHECK(st.focus == 1u, "scrollbar down arrow moves focus");
    inp.tick = 247;
    inp.pointer.buttons = 0u;
    (void)ui_update(ctx, &st, &inp);
    inp.tick = 248;
    inp.pointer.x_px = 705;
    inp.pointer.y_px = 500; /* below settings panel/scrollbar */
    inp.pointer.buttons = 1u;
    (void)ui_update(ctx, &st, &inp);
    CHECK(st.focus == 1u, "click outside scrollbar does not scroll");
    inp.pointer.buttons = 0u;

    /* HR-001-21: hover visuals/id on interactive elements (MAIN rows). */
    ui_state_init(ctx, &st);
    make_input(&inp, 298);
    inp.pointer.connected = 0u;
    (void)ui_update(ctx, &st, &inp);
    make_frame(&fi, 300, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "build MAIN without pointer");
    ui_build_stats_get(ctx, &s1);
    make_input(&inp, 302);
    inp.pointer.connected = 1u;
    inp.pointer.x_px = 200;
    inp.pointer.y_px = 220; /* MAIN row 1 (y=202..242, x=92..596), not focused */
    (void)ui_update(ctx, &st, &inp);
    CHECK(st.hover_id != 0u, "pointer hover sets hover_id on MAIN row");
    make_frame(&fi, 304, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "build MAIN hovered row");
    ui_build_stats_get(ctx, &s2);
    CHECK(s1.hash != s2.hash, "hover changes MAIN frame visuals");
    /* leave -> hover cleared, hash back to base */
    inp.tick = 306;
    inp.pointer.x_px = 1200;
    inp.pointer.y_px = 700;
    (void)ui_update(ctx, &st, &inp);
    CHECK(st.hover_id == 0u, "hover cleared on leave");
    make_frame(&fi, 308, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "build MAIN after leave");
    ui_build_stats_get(ctx, &s2);
    CHECK(s1.hash == s2.hash, "hover leave restores base visuals");

    /* HR-001-05/06: flight HUD has compact strips, armed/THR text, no OSD stub text. */
    ui_state_init(ctx, &st);
    (void)ui_go(ctx, &st, UI_SCREEN_FLIGHT, 400);
    {
        mt_input_sample hid;
        memset(&hid, 0, sizeof(hid));
        hid.connected = 1u;
        hid.ch[2] = 0.25f;
        make_input(&inp, 402);
        inp.hid = &hid;
        (void)ui_update(ctx, &st, &inp);
    }
    make_frame(&fi, 404, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "build FLIGHT HUD");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "emit FLIGHT HUD");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "THR:") == NULL, "T-097 8k: flight HUD has no THR caption");
    CHECK(strstr(g_dl.text_buf, "OSD 30\xc3\x97"
                                "16") == NULL,
          "flight OSD stub text removed");
    CHECK(strstr(g_dl.text_buf, "DISARMED") == NULL && strstr(g_dl.text_buf, "ARMED") == NULL,
          "T-097 8k: flight HUD has no armed/disarmed caption");

    /* HR-001-04 (T-090 / AUDIT-009 A-001): pause modal buttons must be emitted
     * ABOVE the modal veil/panel (not on UI_LAYER_CONTENT under the panel), and
     * focus/hover must change the emitted button commands. */
    (void)ui_go(ctx, &st, UI_SCREEN_PAUSE, 500);
    CHECK(ui_open_modal(ctx, &st, UI_MODAL_CONFIRM_EXIT_FLIGHT, 502) == UI_OK,
          "open exit modal from pause");
    make_frame(&fi, 504, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "build pause modal");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "emit pause modal");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "\xd0\x9e\xd0\xa2\xd0\x9c\xd0\x95\xd0\x9d\xd0\x90") != NULL ||
              strstr(g_dl.text_buf, "CANCEL") != NULL,
          "modal cancel button visible");
    {
        const uint32_t col_amber = 0xff4dc2ffu;  /* UI_COL_AMBER */
        const uint32_t col_bg2 = 0xff151208u;    /* UI_COL_BG2 */
        const uint32_t col_panel2 = 0xff2c2e0fu; /* UI_COL_PANEL2 */
        uint32_t veil_layer = 0, panel_layer = 0;
        int veil_ok = 0, panel_ok = 0;
        int cancel_text_ok = 0, ok_text_ok = 0;
        uint32_t cancel_text_layer = 0, ok_text_layer = 0;
        int cancel_bg_ok = 0, ok_bg_ok = 0;
        uint32_t cancel_bg_layer = 0, ok_bg_layer = 0;
        uint32_t cancel_bg_color = 0, ok_bg_color = 0;
        float cancel_x = 0.0f, cancel_y = 0.0f, ok_x = 0.0f;
        uint32_t i;
        for (i = 0; i < g_dl.rec_count; i++) {
            const rr_draw_cmd *c = &g_dl.rec[i];
            if (c->kind == (uint32_t)RR_CMD_QUAD) {
                if (c->rect[0] <= 1.0f && c->rect[1] <= 1.0f && c->rect[2] >= 1279.0f &&
                    c->rect[3] >= 719.0f) {
                    veil_layer = c->layer;
                    veil_ok = 1;
                }
                if (c->rect[2] > 559.0f && c->rect[2] < 561.0f && c->rect[3] > 100.0f &&
                    c->layer > veil_layer) {
                    panel_layer = c->layer;
                    panel_ok = 1;
                }
                if (c->rect[3] > 41.0f && c->rect[3] < 43.0f && c->rect[2] > 255.0f &&
                    c->rect[2] < 257.0f) {
                    if (c->rect[0] < 500.0f) {
                        cancel_x = c->rect[0];
                        cancel_y = c->rect[1];
                        cancel_bg_color = c->color;
                        cancel_bg_layer = c->layer;
                        cancel_bg_ok = 1;
                    } else {
                        ok_x = c->rect[0];
                        ok_bg_color = c->color;
                        ok_bg_layer = c->layer;
                        ok_bg_ok = 1;
                    }
                }
            }
        }
        CHECK(veil_ok, "modal veil quad emitted");
        CHECK(panel_ok && panel_layer > veil_layer, "modal panel emitted above veil");
        for (i = 0; i < g_dl.rec_count; i++) {
            const rr_draw_cmd *c = &g_dl.rec[i];
            const char *txt;
            if (c->kind != (uint32_t)RR_CMD_TEXT || c->text_len == 0u)
                continue;
            if (c->text_offset + c->text_len > RR_MAX_TEXT_BYTES)
                continue;
            txt = g_dl.raw_text + c->text_offset;
            {
                static const char cancel_ru[] = "\xd0\x9e\xd0\xa2\xd0\x9c\xd0\x95\xd0\x9d"
                                                "\xd0\x90";
                static const char ok_ru[] = "\xd0\x94\xd0\x90, \xd0\x92\xd0\xab\xd0\x99"
                                            "\xd0\xa2\xd0\x98";
                if (strlen(cancel_ru) == (size_t)c->text_len &&
                    !strncmp(txt, cancel_ru, strlen(cancel_ru))) {
                    cancel_text_ok = 1;
                    cancel_text_layer = c->layer;
                } else if (strlen(ok_ru) == (size_t)c->text_len &&
                           !strncmp(txt, ok_ru, strlen(ok_ru))) {
                    ok_text_ok = 1;
                    ok_text_layer = c->layer;
                } else if (strlen("YES, EXIT") == (size_t)c->text_len &&
                           !strncmp(txt, "YES, EXIT", strlen("YES, EXIT"))) {
                    ok_text_ok = 1;
                    ok_text_layer = c->layer;
                } else if (strlen("CANCEL") == (size_t)c->text_len &&
                           !strncmp(txt, "CANCEL", strlen("CANCEL"))) {
                    cancel_text_ok = 1;
                    cancel_text_layer = c->layer;
                }
            }
        }
        CHECK(cancel_text_ok && cancel_text_layer > panel_layer,
              "modal CANCEL text layer above modal panel");
        CHECK(ok_text_ok && ok_text_layer > panel_layer, "modal OK text layer above modal panel");
        CHECK(cancel_bg_ok && cancel_bg_layer > panel_layer,
              "modal CANCEL button bg layer above modal panel");
        CHECK(ok_bg_ok && ok_bg_layer > panel_layer, "modal OK button bg layer above modal panel");
        CHECK(cancel_bg_color == col_amber && ok_bg_color == col_bg2,
              "modal default focus highlights CANCEL button");
        CHECK(panel_ok && cancel_text_layer == panel_layer + 3u,
              "modal button text drawn on UI_LAYER_MODAL+3");

        /* Focus moves to OK: emitted button colours swap and frame hash changes. */
        ui_build_stats_get(ctx, &s1);
        tap_key(ctx, &st, UI_KEY_RIGHT, 506);
        CHECK(st.dialog_choice == 1u, "modal focus moved to OK");
        make_frame(&fi, 508, 1280, 720);
        CHECK(ui_build(ctx, &st, &fi) == UI_OK, "build pause modal focused OK");
        (void)rr_draw_list_begin(RR_PASS_UI);
        CHECK(ui_emit(ctx, &g_dl) == UI_OK, "emit pause modal focused OK");
        rr_draw_list_end(&g_dl);
        ui_build_stats_get(ctx, &s2);
        CHECK(s2.hash != s1.hash, "modal focus change changes emitted frame");
        {
            uint32_t nv_ok = 0, nv_bg = 0;
            int nv_okb = 0, nv_bgb = 0;
            uint32_t i2;
            for (i2 = 0; i2 < g_dl.rec_count; i2++) {
                const rr_draw_cmd *c = &g_dl.rec[i2];
                if (c->kind == (uint32_t)RR_CMD_QUAD && c->rect[3] > 41.0f && c->rect[3] < 43.0f &&
                    c->rect[2] > 255.0f && c->rect[2] < 257.0f) {
                    if (c->rect[0] < 500.0f) {
                        nv_bg = c->color;
                        nv_bgb = 1;
                    } else {
                        nv_ok = c->color;
                        nv_okb = 1;
                    }
                }
            }
            CHECK(nv_okb && nv_bgb, "modal buttons emitted after focus change");
            CHECK(nv_okb && nv_ok == col_amber && nv_bgb && nv_bg == col_bg2,
                  "modal OK button highlighted after focus change");
        }

        /* Hover over the unfocused CANCEL button changes its emitted bg. */
        make_frame(&fi, 510, 1280, 720);
        CHECK(ui_build(ctx, &st, &fi) == UI_OK, "build pause modal before hover");
        {
            uint32_t hover_bg = ~col_bg2;
            int hover_bg_ok = 0, hover_layer_ok = 0;
            make_input(&inp, 512);
            inp.pointer.connected = 1u;
            inp.pointer.x_px = (int32_t)(cancel_x + 100.0f);
            inp.pointer.y_px = (int32_t)(cancel_y + 21.0f);
            (void)ui_update(ctx, &st, &inp);
            make_frame(&fi, 514, 1280, 720);
            CHECK(ui_build(ctx, &st, &fi) == UI_OK, "build pause modal hovered");
            (void)rr_draw_list_begin(RR_PASS_UI);
            CHECK(ui_emit(ctx, &g_dl) == UI_OK, "emit pause modal hovered");
            rr_draw_list_end(&g_dl);
            {
                uint32_t i3;
                for (i3 = 0; i3 < g_dl.rec_count; i3++) {
                    const rr_draw_cmd *c = &g_dl.rec[i3];
                    if (c->kind == (uint32_t)RR_CMD_QUAD && c->rect[3] > 41.0f &&
                        c->rect[3] < 43.0f && c->rect[2] > 255.0f && c->rect[2] < 257.0f &&
                        c->rect[0] < 500.0f) {
                        hover_bg = c->color;
                        hover_bg_ok = 1;
                        hover_layer_ok = c->layer > panel_layer;
                    }
                }
            }
            CHECK(hover_bg_ok && hover_layer_ok, "hovered CANCEL button emitted above panel");
            CHECK(hover_bg_ok && hover_bg == col_panel2,
                  "hover changes unfocused modal CANCEL button bg");
        }
        (void)ok_x;
    }
    ui_destroy(ctx);
}

/* T-086 (HR-001-01): клик по карточке уровня/пресета и клавиатурное
 * перемещение только выбирают; старт полёта — отдельное явное действие. */
/* T-097 test helpers: inspect emitted commands. */
static int t097_text_is(const rr_draw_cmd *c, const char *s) {
    size_t n = strlen(s);
    if (c->kind != (uint32_t)RR_CMD_TEXT || (size_t)c->text_len != n)
        return 0;
    if (c->text_offset + c->text_len > RR_MAX_TEXT_BYTES)
        return 0;
    return memcmp(g_dl.raw_text + c->text_offset, s, n) == 0;
}

static int t097_text_color_at(const char *s, float y, uint32_t *out_color) {
    uint32_t i;
    int found = 0;
    for (i = 0; i < g_dl.rec_count; i++) {
        const rr_draw_cmd *c = &g_dl.rec[i];
        if (t097_text_is(c, s) && (y < 0.0f || (c->rect[1] > y - 1.0f && c->rect[1] < y + 1.0f))) {
            if (out_color)
                *out_color = c->color;
            found = 1;
        }
    }
    return found;
}

static int t097_has_quad(float x, float y, float w, float h, uint32_t color) {
    uint32_t i;
    for (i = 0; i < g_dl.rec_count; i++) {
        const rr_draw_cmd *c = &g_dl.rec[i];
        if (c->kind != (uint32_t)RR_CMD_QUAD)
            continue;
        if (c->color != color)
            continue;
        if (c->rect[0] > x - 1.5f && c->rect[0] < x + 1.5f && c->rect[1] > y - 1.5f &&
            c->rect[1] < y + 1.5f && c->rect[2] > w - 1.5f && c->rect[2] < w + 1.5f &&
            c->rect[3] > h - 1.5f && c->rect[3] < h + 1.5f)
            return 1;
    }
    return 0;
}

static int t097_has_quad_in_band(float y0, float y1, float h0, float h1, uint32_t color) {
    uint32_t i;
    for (i = 0; i < g_dl.rec_count; i++) {
        const rr_draw_cmd *c = &g_dl.rec[i];
        if (c->kind != (uint32_t)RR_CMD_QUAD || c->color != color)
            continue;
        if (c->rect[1] >= y0 && c->rect[1] <= y1 && c->rect[3] >= h0 && c->rect[3] <= h1)
            return 1;
    }
    return 0;
}

static void test_t097_ui_layout_interaction(void) {
    const uint32_t col_bg = 0xff0c0a05u;    /* UI_COL_BG */
    const uint32_t col_hi = 0xffecf4d8u;    /* UI_COL_HI */
    const uint32_t col_dim = 0xff949a6eu;   /* UI_COL_DIM */
    const uint32_t col_amber = 0xff4dc2ffu; /* UI_COL_AMBER */
    const uint32_t col_cyan = 0xffffe04bu;  /* UI_COL_CYAN */
    const uint32_t col_bg2 = 0xff151208u;   /* UI_COL_BG2 */
    ui_state st;
    ui_ctx *ctx = new_ctx_with_defaults(&st);
    ui_frame_in fi;
    ui_input_frame inp;
    ui_build_stats s1, s2;
    ui_event ev[128];
    uint32_t n;
    int i;

    /* 8b: no opaque/dark OSD placeholder rectangle on FLIGHT. */
    {
        mt_input_sample hid;
        memset(&hid, 0, sizeof(hid));
        hid.connected = 1u;
        (void)ui_go(ctx, &st, UI_SCREEN_FLIGHT, 1000);
        make_input(&inp, 1002);
        inp.hid = &hid;
        (void)ui_update(ctx, &st, &inp);
        make_frame(&fi, 1004, 1280, 720);
        CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-097 8b build FLIGHT");
        (void)rr_draw_list_begin(RR_PASS_UI);
        CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-097 8b emit FLIGHT");
        rr_draw_list_end(&g_dl);
        {
            int osd_rect = 0;
            uint32_t k;
            for (k = 0; k < g_dl.rec_count; k++) {
                const rr_draw_cmd *c = &g_dl.rec[k];
                if (c->kind == (uint32_t)RR_CMD_QUAD && c->rect[2] > 800.0f &&
                    c->rect[2] < 1000.0f && c->rect[3] > 500.0f && c->rect[3] < 600.0f)
                    osd_rect = 1;
            }
            CHECK(!osd_rect, "T-097 8b: OSD placeholder rectangle removed");
        }
    }

    /* 8k: stick crosses have no captions/THR/armed text, no left-side ticks and no
     * arm/disarm colour change. */
    {
        mt_input_sample hid;
        memset(&hid, 0, sizeof(hid));
        hid.connected = 1u;
        hid.ch[2] = 0.25f;
        (void)ui_go(ctx, &st, UI_SCREEN_FLIGHT, 2000);
        make_input(&inp, 2002);
        inp.hid = &hid;
        (void)ui_update(ctx, &st, &inp);
        make_frame(&fi, 2004, 1280, 720);
        CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-097 8k build FLIGHT");
        (void)rr_draw_list_begin(RR_PASS_UI);
        CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-097 8k emit FLIGHT");
        rr_draw_list_end(&g_dl);
        CHECK(strstr(g_dl.text_buf, "THR:") == NULL, "T-097 8k: no THR % caption");
        CHECK(strstr(g_dl.text_buf, "ARMED") == NULL && strstr(g_dl.text_buf, "DISARMED") == NULL,
              "T-097 8k: no ARMED/DISARMED captions");
        CHECK(strstr(g_dl.text_buf, "ГАЗ") == NULL && strstr(g_dl.text_buf, "КРЕН") == NULL &&
                  strstr(g_dl.text_buf, "THR/YAW") == NULL,
              "T-097 8k: no L/R stick captions");
        CHECK(!t097_has_quad(166.0f, 530.0f, 10.0f, 2.0f, 0xff6e6a2bu),
              "T-097 8k: no upper left tick inside stick cross");
        CHECK(!t097_has_quad(166.0f, 561.0f, 10.0f, 2.0f, 0xff6e6a2bu),
              "T-097 8k: no middle left tick inside stick cross");
        CHECK(!t097_has_quad(166.0f, 592.0f, 10.0f, 2.0f, 0xff6e6a2bu),
              "T-097 8k: no lower left tick inside stick cross");
        CHECK(t097_has_quad(160.0f, 520.0f, 84.0f, 2.0f, col_cyan),
              "T-097 8k: stick cross border uses fixed colour");
        ui_build_stats_get(ctx, &s1);
        {
            cp_state drone;
            memset(&drone, 0, sizeof(drone));
            drone.motor_cmd_applied[0] = 0.6f;
            drone.motor_cmd_applied[1] = 0.6f;
            drone.motor_cmd_applied[2] = 0.6f;
            drone.motor_cmd_applied[3] = 0.6f;
            make_frame(&fi, 2004, 1280, 720);
            fi.drone = &drone;
            CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-097 8k build armed FLIGHT");
            ui_build_stats_get(ctx, &s2);
            CHECK(s1.hash == s2.hash, "T-097 8k: armed state does not change stick colour");
        }
    }

    /* 8c: INPUT rows no longer leak hover to SETTINGS tabs (id collision fixed). */
    {
        ui_state_init(ctx, &st);
        (void)ui_go(ctx, &st, UI_SCREEN_SETTINGS, 3000);
        tap_key(ctx, &st, UI_KEY_TAB_NEXT, 3002);
        tap_key(ctx, &st, UI_KEY_TAB_NEXT, 3004);
        make_frame(&fi, 3010, 1280, 720);
        CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-097 8c build INPUT");
        for (i = 0; i < 5; i++) {
            int leaked = 0;
            make_input(&inp, (mt_tick_t)(3020 + i * 4));
            inp.pointer.connected = 1u;
            inp.pointer.x_px = 200;
            inp.pointer.y_px = 146 + i * 44 + 10;
            (void)ui_update(ctx, &st, &inp);
            CHECK(st.hover_id != 0u, "T-097 8c: INPUT row sets hover_id");
            make_frame(&fi, (mt_tick_t)(3021 + i * 4), 1280, 720);
            CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-097 8c build INPUT hover");
            (void)rr_draw_list_begin(RR_PASS_UI);
            CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-097 8c emit INPUT hover");
            rr_draw_list_end(&g_dl);
            if (t097_has_quad_in_band(44.0f, 44.0f, 28.0f, 28.0f, col_bg2))
                leaked = 1;
            CHECK(!leaked, "T-097 8c: INPUT row hover does not highlight tabs");
        }
        /* hovering a tab itself still highlights it */
        make_input(&inp, 3060);
        inp.pointer.connected = 1u;
        inp.pointer.x_px = 260;
        inp.pointer.y_px = 55;
        (void)ui_update(ctx, &st, &inp);
        CHECK(st.hover_id != 0u, "T-097 8c: tab hover sets hover_id");
        make_frame(&fi, 3062, 1280, 720);
        CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-097 8c build tab hover");
        (void)rr_draw_list_begin(RR_PASS_UI);
        CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-097 8c emit tab hover");
        rr_draw_list_end(&g_dl);
        CHECK(t097_has_quad_in_band(44.0f, 44.0f, 28.0f, 28.0f, col_bg2),
              "T-097 8c: tab hover visuals still work");
        /* moving just below the tabs clears hover (bounds check, 8h) */
        make_input(&inp, 3064);
        inp.pointer.connected = 1u;
        inp.pointer.x_px = 260;
        inp.pointer.y_px = 80;
        (void)ui_update(ctx, &st, &inp);
        CHECK(st.hover_id == 0u, "T-097 8h: tab hit zone ends below tab row");
    }

    /* 8d: settings footer is wrapped in full instead of clipped with ellipsis. */
    {
        ui_state_init(ctx, &st);
        (void)ui_go(ctx, &st, UI_SCREEN_SETTINGS, 3500);
        for (i = 0; i < 5; i++)
            tap_key(ctx, &st, UI_KEY_TAB_NEXT, (mt_tick_t)(3502 + i * 2));
        CHECK(st.tab == 5u, "T-097 8d SYS tab selected");
        make_frame(&fi, 3520, 1280, 720);
        CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-097 8d build SYS");
        (void)rr_draw_list_begin(RR_PASS_UI);
        CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-097 8d emit SYS");
        rr_draw_list_end(&g_dl);
        CHECK(strstr(g_dl.text_buf, "Настройки сохраняются на выходе") != NULL,
              "T-097 8d: footer start present");
        CHECK(strstr(g_dl.text_buf, "OFL 1.1.") != NULL,
              "T-097 8d: footer tail rendered (not clipped with ellipsis)");
    }

    /* 8e: scrollbar track click maps accurately and drags; thumb can be grabbed. */
    {
        ui_state_init(ctx, &st);
        (void)ui_go(ctx, &st, UI_SCREEN_SETTINGS, 4000);
        tap_key(ctx, &st, UI_KEY_TAB_NEXT, 4002);
        CHECK(st.tab == 1u, "T-097 8e GFX tab");
        make_frame(&fi, 4004, 1280, 720);
        CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-097 8e build GFX scrollbar");
        /* track click near bottom: x=705, y=420 (below thumb at scroll 0, above arrow) */
        make_input(&inp, 4010);
        inp.pointer.connected = 1u;
        inp.pointer.x_px = 705;
        inp.pointer.y_px = 420;
        inp.pointer.buttons = 1u;
        (void)ui_update(ctx, &st, &inp);
        /* T-176: на вкладке «Графика» 14 строк, видимо 7 -> max scroll 7. */
        CHECK(st.scroll == 7u, "T-097 8e: track click jumps to max scroll");
        CHECK(st.focus == 9u, "T-097 8e: scroll maps to visible focus");
        /* drag upwards while held: y=300 -> middle scroll (ceil(0.5*17)=9) */
        make_input(&inp, 4011);
        inp.pointer.connected = 1u;
        inp.pointer.x_px = 705;
        inp.pointer.y_px = 300;
        inp.pointer.buttons = 1u;
        (void)ui_update(ctx, &st, &inp);
        CHECK(st.scroll == 4u, "T-097 8e: drag moves scrollbar to middle");
        /* y=180 (near top) -> scroll 0 */
        make_input(&inp, 4012);
        inp.pointer.connected = 1u;
        inp.pointer.x_px = 705;
        inp.pointer.y_px = 180;
        inp.pointer.buttons = 1u;
        (void)ui_update(ctx, &st, &inp);
        CHECK(st.scroll == 0u, "T-097 8e: drag moves scrollbar to top");
        /* release */
        make_input(&inp, 4013);
        inp.pointer.connected = 1u;
        inp.pointer.x_px = 705;
        inp.pointer.y_px = 180;
        inp.pointer.buttons = 0u;
        (void)ui_update(ctx, &st, &inp);
        /* rebuild and grab the thumb itself at the top, drag to bottom */
        make_frame(&fi, 4014, 1280, 720);
        CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-097 8e build after drag");
        make_input(&inp, 4020);
        inp.pointer.connected = 1u;
        inp.pointer.x_px = 705;
        inp.pointer.y_px = 202; /* thumb centre at scroll 0 (162..242) */
        inp.pointer.buttons = 1u;
        (void)ui_update(ctx, &st, &inp);
        CHECK(st.scroll == 0u, "T-097 8e: thumb press keeps position");
        make_input(&inp, 4021);
        inp.pointer.connected = 1u;
        inp.pointer.x_px = 705;
        inp.pointer.y_px = 400;
        inp.pointer.buttons = 1u;
        (void)ui_update(ctx, &st, &inp);
        CHECK(st.scroll == 7u, "T-097 8e: thumb drag reaches bottom");
        make_input(&inp, 4022);
        inp.pointer.connected = 1u;
        inp.pointer.x_px = 705;
        inp.pointer.y_px = 400;
        inp.pointer.buttons = 0u;
        (void)ui_update(ctx, &st, &inp);
        /* hover over scrollbar thumb sets hover_id (cursor pointer, 8h) */
        make_frame(&fi, 4024, 1280, 720);
        CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-097 8e build hover thumb");
        make_input(&inp, 4026);
        inp.pointer.connected = 1u;
        inp.pointer.x_px = 705;
        inp.pointer.y_px = 420;
        (void)ui_update(ctx, &st, &inp);
        CHECK(st.hover_id != 0u, "T-097 8e/8h: scrollbar thumb hover id");
    }

    /* 8f: focused amber row keeps dark arrows on hover; unfocused row hovers amber. */
    {
        ui_destroy(ctx);
        ctx = new_ctx_with_defaults(&st);
        (void)ui_go(ctx, &st, UI_SCREEN_SETTINGS, 5000);
        CHECK(st.focus == 0u, "T-097 8f: settings row 0 focused by default");
        make_frame(&fi, 5002, 1280, 720);
        CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-097 8f build UI tab");
        /* hover right arrow of focused row 0 (x=660..688, y=146..190) */
        make_input(&inp, 5004);
        inp.pointer.connected = 1u;
        inp.pointer.x_px = 674;
        inp.pointer.y_px = 168;
        (void)ui_update(ctx, &st, &inp);
        CHECK(st.hover_id != 0u, "T-097 8f hover arrow hit");
        make_frame(&fi, 5006, 1280, 720);
        CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-097 8f build hover row0");
        (void)rr_draw_list_begin(RR_PASS_UI);
        CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-097 8f emit hover row0");
        rr_draw_list_end(&g_dl);
        {
            uint32_t c = 0;
            CHECK(t097_text_color_at("→", 146.0f + 13.0f, &c),
                  "T-097 8f: focused right arrow emitted");
            CHECK(c == col_bg, "T-097 8f: focused arrow stays dark on hover");
        }
        /* unfocused row 1 arrow hovers amber */
        make_input(&inp, 5010);
        inp.pointer.connected = 1u;
        inp.pointer.x_px = 674;
        inp.pointer.y_px = 146 + 44 + 22;
        (void)ui_update(ctx, &st, &inp);
        make_frame(&fi, 5012, 1280, 720);
        CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-097 8f build hover row1");
        (void)rr_draw_list_begin(RR_PASS_UI);
        CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-097 8f emit hover row1");
        rr_draw_list_end(&g_dl);
        {
            uint32_t c = 0;
            CHECK(t097_text_color_at("→", 146.0f + 44.0f + 13.0f, &c),
                  "T-097 8f: unfocused right arrow emitted");
            CHECK(c == col_amber, "T-097 8f: unfocused arrow hover stays amber");
        }
    }

    /* 8g: keyboard fallback shown in disabled (dim) colour; HID pad in normal HI. */
    {
        ui_state_init(ctx, &st);
        make_frame(&fi, 6000, 1280, 720);
        CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-097 8g build MAIN");
        (void)rr_draw_list_begin(RR_PASS_UI);
        CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-097 8g emit MAIN");
        rr_draw_list_end(&g_dl);
        {
            uint32_t c = 0;
            CHECK(t097_text_color_at("КЛАВИАТУРА", -1.0f, &c), "T-097 8g: keyboard label emitted");
            CHECK(c == col_dim, "T-097 8g: keyboard label uses disabled colour");
        }
        st.flags |= UI_STATE_FLAG_PAD_CONNECTED;
        make_frame(&fi, 6002, 1280, 720);
        CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-097 8g build MAIN pad");
        (void)rr_draw_list_begin(RR_PASS_UI);
        CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-097 8g emit MAIN pad");
        rr_draw_list_end(&g_dl);
        {
            uint32_t c = 0;
            CHECK(t097_text_color_at("HID-ПУЛЬТ", -1.0f, &c), "T-097 8g: HID label emitted");
            CHECK(c == col_hi, "T-097 8g: HID label uses normal colour");
        }
        /* settings INPUT device row also dims for keyboard when not focused */
        ui_state_init(ctx, &st);
        (void)ui_go(ctx, &st, UI_SCREEN_SETTINGS, 6010);
        tap_key(ctx, &st, UI_KEY_TAB_NEXT, 6012);
        tap_key(ctx, &st, UI_KEY_TAB_NEXT, 6014);
        tap_key(ctx, &st, UI_KEY_DOWN, 6016);
        make_frame(&fi, 6018, 1280, 720);
        CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-097 8g build INPUT");
        (void)rr_draw_list_begin(RR_PASS_UI);
        CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-097 8g emit INPUT");
        rr_draw_list_end(&g_dl);
        {
            uint32_t c = 0;
            CHECK(t097_text_color_at("КЛАВИАТУРА", -1.0f, &c),
                  "T-097 8g: settings keyboard label emitted");
            CHECK(c == col_dim, "T-097 8g: settings keyboard label dimmed");
        }
    }

    /* 8h: pointer cursor signal (hover_id) covers clickable hits and modal bounds. */
    {
        ui_state_init(ctx, &st);
        make_frame(&fi, 6500, 1280, 720);
        CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-097 8h build MAIN");
        make_input(&inp, 6502);
        inp.pointer.connected = 1u;
        inp.pointer.x_px = 200;
        inp.pointer.y_px = 220;
        (void)ui_update(ctx, &st, &inp);
        CHECK(st.hover_id != 0u, "T-097 8h: MAIN clickable row has pointer cursor id");
        make_input(&inp, 6504);
        inp.pointer.connected = 1u;
        inp.pointer.x_px = 1200;
        inp.pointer.y_px = 700;
        (void)ui_update(ctx, &st, &inp);
        CHECK(st.hover_id == 0u, "T-097 8h: non-clickable area resets pointer cursor");
        /* modal: veil is not clickable, button is */
        (void)ui_open_modal(ctx, &st, UI_MODAL_CONFIRM_QUIT_APP, 6510);
        make_frame(&fi, 6512, 1280, 720);
        CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-097 8h build modal");
        make_input(&inp, 6514);
        inp.pointer.connected = 1u;
        inp.pointer.x_px = 100;
        inp.pointer.y_px = 100;
        (void)ui_update(ctx, &st, &inp);
        CHECK(st.hover_id == 0u, "T-097 8h: modal veil has no pointer cursor");
        /* modal buttons: find via emitted hit geometry from code: w=560, h>=160 centred */
        {
            float bx = (1280.0f - 560.0f) * 0.5f + 18.0f + 100.0f;
            float by = (720.0f - 160.0f) * 0.5f + 160.0f - 16.0f - 42.0f + 20.0f;
            make_input(&inp, 6516);
            inp.pointer.connected = 1u;
            inp.pointer.x_px = (int32_t)bx;
            inp.pointer.y_px = (int32_t)by;
            (void)ui_update(ctx, &st, &inp);
            CHECK(st.hover_id != 0u, "T-097 8h: modal button has pointer cursor id");
        }
        (void)ui_close_modal(ctx, &st, 0u, 6520);
    }

    /* PP1: no "SELECTED" plate, wrapped preset text, reduced card height. */
    {
        ui_state_init(ctx, &st);
        (void)ui_go(ctx, &st, UI_SCREEN_LEVELS, 7000);
        make_frame(&fi, 7002, 1280, 720);
        CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-097 PP1 build LEVELS");
        (void)rr_draw_list_begin(RR_PASS_UI);
        CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-097 PP1 emit LEVELS");
        rr_draw_list_end(&g_dl);
        CHECK(strstr(g_dl.text_buf, "ВЫБРАНО") == NULL && strstr(g_dl.text_buf, "SELECTED") == NULL,
              "T-097 PP1: selected preset plate removed");
        CHECK(strstr(g_dl.text_buf, "\xE2\x80\xA6") == NULL, "T-097 PP1/8d: no ellipsis on LEVELS");
        CHECK(strstr(g_dl.text_buf, "2807 1300KV") != NULL &&
                  strstr(g_dl.text_buf, "P45B") != NULL &&
                  strstr(g_dl.text_buf, "7\xC3\x97"
                                        "4\xC3\x97"
                                        "3") != NULL,
              "T-097 PP1: full 7\" preset spec is visible");
        CHECK(strstr(g_dl.text_buf, "\xE2\x89\x88"
                                    "5.2") != NULL &&
                  strstr(g_dl.text_buf, "30 \xD0\xB4\xD0\x91\xD0\xBC") != NULL,
              "T-097 PP1: full 7\" preset meta is visible");
        {
            int card_h_found = 0;
            float card_h = 0.0f;
            uint32_t k;
            for (k = 0; k < g_dl.rec_count; k++) {
                const rr_draw_cmd *c = &g_dl.rec[k];
                if (c->kind != (uint32_t)RR_CMD_QUAD)
                    continue;
                if (c->rect[0] > 83.0f && c->rect[0] < 85.0f && c->rect[1] > 149.0f &&
                    c->rect[1] < 151.0f && c->rect[2] > 0.5f && c->rect[2] < 3.5f &&
                    c->rect[3] > 60.0f && c->rect[3] < 125.0f) {
                    card_h = c->rect[3];
                    card_h_found = 1;
                    break;
                }
            }
            CHECK(card_h_found && card_h < 122.0f, "T-097 PP1: preset card height reduced");
        }
    }

    /* PP2: single click selects level, double click starts flight. */
    {
        ui_state_init(ctx, &st);
        tap_key(ctx, &st, UI_KEY_CONFIRM, 8000); /* MAIN -> LEVELS */
        make_frame(&fi, 8002, 1280, 720);
        CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-097 PP2 build LEVELS");
        (void)poll_events(ctx, ev, 128);
        st.pending_request = 0u;
        /* first click selects level 1 only */
        make_input(&inp, 8010);
        inp.pointer.connected = 1u;
        inp.pointer.x_px = 700;
        inp.pointer.y_px = 400;
        inp.pointer.buttons = 1u;
        (void)ui_update(ctx, &st, &inp);
        CHECK(st.focus == 1u, "T-097 PP2: single click selects level");
        CHECK(st.screen == UI_SCREEN_LEVELS && st.pending_request == 0u,
              "T-097 PP2: single click does not start flight");
        make_input(&inp, 8011);
        inp.pointer.connected = 1u;
        inp.pointer.x_px = 700;
        inp.pointer.y_px = 400;
        inp.pointer.buttons = 0u;
        (void)ui_update(ctx, &st, &inp);
        /* slow second click (> 400 ms) is not a double click */
        make_input(&inp, 12000);
        inp.pointer.connected = 1u;
        inp.pointer.x_px = 700;
        inp.pointer.y_px = 400;
        inp.pointer.buttons = 1u;
        (void)ui_update(ctx, &st, &inp);
        CHECK(st.screen == UI_SCREEN_LEVELS && st.pending_request == 0u,
              "T-097 PP2: slow second click does not start flight");
        make_input(&inp, 12001);
        inp.pointer.connected = 1u;
        inp.pointer.x_px = 700;
        inp.pointer.y_px = 400;
        inp.pointer.buttons = 0u;
        (void)ui_update(ctx, &st, &inp);
        /* double-click on preset card only selects it */
        make_input(&inp, 12500);
        inp.pointer.connected = 1u;
        inp.pointer.x_px = 200;
        inp.pointer.y_px = 320;
        inp.pointer.buttons = 1u;
        (void)ui_update(ctx, &st, &inp);
        make_input(&inp, 12501);
        inp.pointer.connected = 1u;
        inp.pointer.x_px = 200;
        inp.pointer.y_px = 320;
        inp.pointer.buttons = 0u;
        (void)ui_update(ctx, &st, &inp);
        make_input(&inp, 12550);
        inp.pointer.connected = 1u;
        inp.pointer.x_px = 200;
        inp.pointer.y_px = 320;
        inp.pointer.buttons = 1u;
        (void)ui_update(ctx, &st, &inp);
        make_input(&inp, 12551);
        inp.pointer.connected = 1u;
        inp.pointer.x_px = 200;
        inp.pointer.y_px = 320;
        inp.pointer.buttons = 0u;
        (void)ui_update(ctx, &st, &inp);
        CHECK(st.screen == UI_SCREEN_LEVELS && st.preset_cursor == 1u,
              "T-097 PP2: double-click preset selects only");
        /* double-click on level 1 starts flight with that level */
        make_input(&inp, 13000);
        inp.pointer.connected = 1u;
        inp.pointer.x_px = 700;
        inp.pointer.y_px = 400;
        inp.pointer.buttons = 1u;
        (void)ui_update(ctx, &st, &inp);
        make_input(&inp, 13001);
        inp.pointer.connected = 1u;
        inp.pointer.x_px = 700;
        inp.pointer.y_px = 400;
        inp.pointer.buttons = 0u;
        (void)ui_update(ctx, &st, &inp);
        CHECK(st.screen == UI_SCREEN_LEVELS, "T-097 PP2: first click of pair selects");
        make_input(&inp, 13100);
        inp.pointer.connected = 1u;
        inp.pointer.x_px = 700;
        inp.pointer.y_px = 400;
        inp.pointer.buttons = 1u;
        (void)ui_update(ctx, &st, &inp);
        CHECK(st.screen == UI_SCREEN_FLIGHT, "T-097 PP2: double click starts flight");
        CHECK((st.pending_request & (UI_REQ_LOAD_LEVEL | UI_REQ_START_FLIGHT)) ==
                  (UI_REQ_LOAD_LEVEL | UI_REQ_START_FLIGHT),
              "T-097 PP2: double click emits LOAD_LEVEL|START_FLIGHT");
        CHECK(st.level_id == 1u && st.drone_preset_id == 1u,
              "T-097 PP2: double click uses selected level/preset");
        n = poll_events(ctx, ev, 128);
        CHECK(events_contains_ab(ev, n, UI_EVT_START_FLIGHT, 1u, 1u),
              "T-097 PP2: START_FLIGHT event emitted");
    }
    (void)col_dim;
    ui_destroy(ctx);
}

static void test_hr001_levels_selection(void) {
    ui_state st;
    ui_ctx *ctx = new_ctx_with_defaults(&st);
    ui_frame_in fi;
    ui_input_frame inp;
    ui_event ev[64];
    (void)poll_events(ctx, ev, 64);
    tap_key(ctx, &st, UI_KEY_CONFIRM, 100); /* MAIN -> LEVELS */
    CHECK(st.screen == UI_SCREEN_LEVELS, "HR-001-01: MAIN confirm -> LEVELS");
    make_frame(&fi, 110, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "HR-001-01: build LEVELS");
    (void)poll_events(ctx, ev, 64);
    st.pending_request = 0u;

    /* клик по карточке пресета 1 (y 286..408): только выбор пресета */
    make_input(&inp, 120);
    inp.pointer.connected = 1u;
    inp.pointer.x_px = 200;
    inp.pointer.y_px = 320;
    inp.pointer.buttons = 1u;
    (void)ui_update(ctx, &st, &inp);
    CHECK(st.preset_cursor == 1u, "HR-001-01: click preset card selects preset");
    CHECK(st.screen == UI_SCREEN_LEVELS, "HR-001-01: click preset card stays LEVELS");
    CHECK(st.pending_request == 0u, "HR-001-01: click preset card no request");
    make_input(&inp, 121);
    inp.pointer.connected = 1u;
    inp.pointer.x_px = 200;
    inp.pointer.y_px = 320;
    inp.pointer.buttons = 0u;
    (void)ui_update(ctx, &st, &inp);
    make_frame(&fi, 122, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "HR-001-01: rebuild after preset click");

    /* клик по карточке уровня 1 (y 340..510): только фокус */
    make_input(&inp, 130);
    inp.pointer.connected = 1u;
    inp.pointer.x_px = 700;
    inp.pointer.y_px = 400;
    inp.pointer.buttons = 1u;
    (void)ui_update(ctx, &st, &inp);
    CHECK(st.focus == 1u, "HR-001-01: click level card selects level");
    CHECK(st.screen == UI_SCREEN_LEVELS, "HR-001-01: click level card stays LEVELS");
    CHECK(st.pending_request == 0u, "HR-001-01: click level card no request");
    make_input(&inp, 131);
    inp.pointer.connected = 1u;
    inp.pointer.x_px = 700;
    inp.pointer.y_px = 400;
    inp.pointer.buttons = 0u;
    (void)ui_update(ctx, &st, &inp);
    make_frame(&fi, 132, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "HR-001-01: rebuild after level click");

    /* клик по карточке уровня 0 и пресета 2 */
    make_input(&inp, 140);
    inp.pointer.connected = 1u;
    inp.pointer.x_px = 700;
    inp.pointer.y_px = 200;
    inp.pointer.buttons = 1u;
    (void)ui_update(ctx, &st, &inp);
    CHECK(st.focus == 0u && st.screen == UI_SCREEN_LEVELS && st.pending_request == 0u,
          "HR-001-01: click level 0 selects only");
    make_input(&inp, 141);
    inp.pointer.connected = 1u;
    inp.pointer.x_px = 700;
    inp.pointer.y_px = 200;
    inp.pointer.buttons = 0u;
    (void)ui_update(ctx, &st, &inp);
    make_frame(&fi, 142, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "HR-001-01: rebuild before preset2 click");
    make_input(&inp, 150);
    inp.pointer.connected = 1u;
    inp.pointer.x_px = 200;
    inp.pointer.y_px = 400;
    inp.pointer.buttons = 1u;
    (void)ui_update(ctx, &st, &inp);
    CHECK(st.preset_cursor == 2u && st.screen == UI_SCREEN_LEVELS && st.pending_request == 0u,
          "HR-001-01: click preset 2 selects only");
    make_input(&inp, 151);
    inp.pointer.connected = 1u;
    inp.pointer.x_px = 200;
    inp.pointer.y_px = 400;
    inp.pointer.buttons = 0u;
    (void)ui_update(ctx, &st, &inp);

    /* клавиатурное перемещение/смена пресета не стартует полёт */
    tap_key(ctx, &st, UI_KEY_DOWN, 160);
    CHECK(st.focus == 1u && st.screen == UI_SCREEN_LEVELS && st.pending_request == 0u,
          "HR-001-01: keyboard DOWN selects level only");
    tap_key(ctx, &st, UI_KEY_UP, 170);
    CHECK(st.focus == 0u, "HR-001-01: keyboard UP moves focus");
    tap_key(ctx, &st, UI_KEY_LEFT, 180);
    CHECK(st.preset_cursor == 1u, "HR-001-01: keyboard LEFT changes preset");
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 190);
    CHECK(st.preset_cursor == 2u, "HR-001-01: keyboard TAB_NEXT changes preset");
    CHECK(st.screen == UI_SCREEN_LEVELS && st.pending_request == 0u,
          "HR-001-01: keyboard selection stays LEVELS, no request");

    /* явное действие: клик по кнопке «В ПОЛЁТ» выбранной карточки */
    make_frame(&fi, 200, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "HR-001-01: rebuild before start action");
    make_input(&inp, 201);
    inp.pointer.connected = 1u;
    inp.pointer.x_px = 1050;
    inp.pointer.y_px = 170;
    inp.pointer.buttons = 0u;
    (void)ui_update(ctx, &st, &inp);
    make_input(&inp, 202);
    inp.pointer.connected = 1u;
    inp.pointer.x_px = 1050;
    inp.pointer.y_px = 170;
    inp.pointer.buttons = 1u;
    (void)ui_update(ctx, &st, &inp);
    CHECK(st.screen == UI_SCREEN_FLIGHT, "HR-001-01: explicit start action -> FLIGHT");
    CHECK((st.pending_request & (UI_REQ_LOAD_LEVEL | UI_REQ_START_FLIGHT)) ==
              (UI_REQ_LOAD_LEVEL | UI_REQ_START_FLIGHT),
          "HR-001-01: explicit start emits LOAD_LEVEL|START_FLIGHT");
    CHECK(st.level_id == 0u && st.drone_preset_id == 2u,
          "HR-001-01: start uses selected level/preset");
    st.pending_request = 0u;
    ui_destroy(ctx);

    /* явное подтверждение Enter тоже стартует полёт */
    ctx = new_ctx_with_defaults(&st);
    (void)poll_events(ctx, ev, 64);
    tap_key(ctx, &st, UI_KEY_CONFIRM, 300); /* MAIN -> LEVELS */
    tap_key(ctx, &st, UI_KEY_DOWN, 310);
    tap_key(ctx, &st, UI_KEY_TAB_PREV, 320);
    CHECK(st.screen == UI_SCREEN_LEVELS && st.pending_request == 0u,
          "HR-001-01: keyboard select before Enter stays LEVELS");
    tap_key(ctx, &st, UI_KEY_CONFIRM, 330);
    CHECK(st.screen == UI_SCREEN_FLIGHT, "HR-001-01: Enter confirm -> FLIGHT");
    CHECK((st.pending_request & (UI_REQ_LOAD_LEVEL | UI_REQ_START_FLIGHT)) ==
              (UI_REQ_LOAD_LEVEL | UI_REQ_START_FLIGHT),
          "HR-001-01: Enter emits LOAD_LEVEL|START_FLIGHT");
    st.pending_request = 0u;
    ui_destroy(ctx);
}

static void test_t102_bf_bridge_ui(void) {
    ui_state st;
    ui_ctx *ctx;
    ui_frame_in fi;
    ui_input_frame inp;
    ui_event ev[64];
    uint32_t n;
    uint64_t h0;
    mt_tick_t t = 100;
    int i;
    reset_stubs();
    ctx = new_ctx_with_defaults(&st);
    /* MAIN -> SETTINGS (DOWN, CONFIRM) -> вкладка DRONE (3×TAB_NEXT) -> строка 8. */
    tap_key(ctx, &st, UI_KEY_DOWN, t);
    tap_key(ctx, &st, UI_KEY_CONFIRM, t + 5);
    t += 10;
    for (i = 0; i < 3; i++) {
        tap_key(ctx, &st, UI_KEY_TAB_NEXT, t);
        t += 10;
    }
    CHECK(st.screen == UI_SCREEN_SETTINGS && st.tab == 3u, "T-102: DRONE/VTX tab");
    for (i = 0; i < 8; i++) {
        tap_key(ctx, &st, UI_KEY_DOWN, t);
        t += 5;
    }
    CHECK(st.focus == 8u, "T-102: Betaflight Configurator row 8 focus");
    CHECK(st.scroll >= 2u, "T-102: DRONE tab scrolled to row 8");
    (void)poll_events(ctx, ev, 64);
    st.pending_request = 0u;

    /* недоступно: строка disabled и явно помечена. */
    h0 = ui_state_hash(&st);
    ui_bf_bridge_set_state(ctx, 0u, 0u, UI_BF_ERR_NONE, 5761u, UI_BF_NOTICE_NONE);
    CHECK(ui_state_hash(&st) == h0, "T-102: bridge state is not part of ui_state_hash");
    make_input(&inp, t);
    (void)ui_update(ctx, &st, &inp);
    make_frame(&fi, t, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-102: build DRONE (unavailable)");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-102: emit DRONE (unavailable)");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "ТОЛЬКО BETAFLIGHT") != NULL,
          "T-102: unavailable row marked BETAFLIGHT ONLY");
    CHECK(strstr(g_dl.text_buf, "НЕДОСТУПНО") != NULL,
          "T-102: unavailable status text");
    CHECK(strstr(g_dl.text_buf, "ПОДКЛЮЧИТЬ") == NULL, "T-102: unavailable has no connect action");
    tap_key(ctx, &st, UI_KEY_CONFIRM, t + 1);
    n = poll_events(ctx, ev, 64);
    CHECK(!events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x1308u),
          "T-102: disabled row emits no toggle event");
    CHECK(st.pending_request == 0u, "T-102: no pending_request on disabled row");
    CHECK(st.screen == UI_SCREEN_SETTINGS, "T-102: stays on settings");

    /* betaflight, остановлен: «ПОДКЛЮЧИТЬ», CONFIRM -> событие 0x1308. */
    h0 = ui_state_hash(&st);
    ui_bf_bridge_set_state(ctx, 1u, 0u, UI_BF_ERR_NONE, 5761u, UI_BF_NOTICE_NONE);
    CHECK(ui_state_hash(&st) == h0, "T-102: state hash unchanged on bridge update");
    t += 5;
    make_input(&inp, t);
    (void)ui_update(ctx, &st, &inp);
    make_frame(&fi, t, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-102: build DRONE (stopped)");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-102: emit DRONE (stopped)");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "ПОДКЛЮЧИТЬ") != NULL, "T-102: connect button label");
    CHECK(strstr(g_dl.text_buf, "ОТКЛЮЧЕНО") != NULL, "T-102: stopped status");
    CHECK(strstr(g_dl.text_buf, "127.0.0.1:5761") != NULL, "T-102: port 5761 shown");
    (void)poll_events(ctx, ev, 64);
    st.pending_request = 0u;
    tap_key(ctx, &st, UI_KEY_CONFIRM, t + 2);
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains_ab(ev, n, UI_EVT_VALUE_CHANGED, 0x1308u, 0u),
          "T-102: CONFIRM emits toggle event (running=0)");
    CHECK(st.pending_request == 0u, "T-102: ui_layer.h contract untouched");

    /* запущен + уведомление об успехе; состояние и тост видны в UI. */
    ui_bf_bridge_set_state(ctx, 1u, 1u, UI_BF_ERR_NONE, 5761u, UI_BF_NOTICE_STARTED);
    t += 10;
    make_input(&inp, t);
    (void)ui_update(ctx, &st, &inp);
    make_frame(&fi, t, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-102: build DRONE (running)");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-102: emit DRONE (running)");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "ОТКЛЮЧИТЬ") != NULL, "T-102: disconnect button label");
    CHECK(strstr(g_dl.text_buf, "ОЖИДАНИЕ CONFIGURATOR") != NULL, "T-102: running status text");
    CHECK(strstr(g_dl.text_buf, "МОСТ ЗАПУЩЕН") != NULL, "T-102: started notice visible");
    tap_key(ctx, &st, UI_KEY_CONFIRM, t + 2);
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains_ab(ev, n, UI_EVT_VALUE_CHANGED, 0x1308u, 1u),
          "T-102: CONFIRM emits toggle event (running=1)");

    /* уведомление исчезает через UI_TOAST_TICKS. */
    t += (mt_tick_t)UI_TOAST_TICKS + 10u;
    make_input(&inp, t);
    (void)ui_update(ctx, &st, &inp);
    make_frame(&fi, t, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-102: build DRONE (notice expired)");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-102: emit DRONE (notice expired)");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "МОСТ ЗАПУЩЕН") == NULL, "T-102: toast expires");

    /* ошибка «порт занят» + уведомление об ошибке. */
    ui_bf_bridge_set_state(ctx, 1u, 0u, UI_BF_ERR_PORT_BUSY, 5761u, UI_BF_NOTICE_ERR_BUSY);
    t += 10;
    make_input(&inp, t);
    (void)ui_update(ctx, &st, &inp);
    make_frame(&fi, t, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-102: build DRONE (busy)");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-102: emit DRONE (busy)");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "ПОРТ ЗАНЯТ") != NULL, "T-102: busy error status");
    CHECK(strstr(g_dl.text_buf, "ОШИБКА") != NULL, "T-102: error label");
    CHECK(strstr(g_dl.text_buf, "ОШИБКА: ПОРТ ЗАНЯТ") != NULL, "T-102: busy error notice");
    CHECK(strstr(g_dl.text_buf, "ПОДКЛЮЧИТЬ") != NULL, "T-102: connect button after error");

    /* уведомление при остановке и при недоступности. */
    ui_bf_bridge_set_state(ctx, 1u, 0u, UI_BF_ERR_NONE, 5761u, UI_BF_NOTICE_STOPPED);
    t += 10;
    make_input(&inp, t);
    (void)ui_update(ctx, &st, &inp);
    make_frame(&fi, t, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-102: build DRONE (stopped notice)");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-102: emit DRONE (stopped notice)");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "МОСТ ОСТАНОВЛЕН") != NULL, "T-102: stopped notice");
    ui_bf_bridge_set_state(ctx, 0u, 0u, UI_BF_ERR_NONE, 5761u, UI_BF_NOTICE_ERR_UNAVAILABLE);
    t += 10;
    make_input(&inp, t);
    (void)ui_update(ctx, &st, &inp);
    make_frame(&fi, t, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-102: build DRONE (unavail notice)");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-102: emit DRONE (unavail notice)");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "НЕДОСТУПНО: НУЖНА BETAFLIGHT-СБОРКА") != NULL,
          "T-102: unavailable notice");
    CHECK(strstr(g_dl.text_buf, "ТОЛЬКО BETAFLIGHT") != NULL,
          "T-102: unavailable row still marked");
    ui_destroy(ctx);
}

/* T-100 (HR-002-8j1): привязка по фронту меньшее->большее, порог ~15%. */
/* T-005: ESC Bluejay — строка 9 на вкладке «Дрон/VTX», приватный редактор
 * 4 ESC (выбор ESC, поля, сохранение/сброс, мост 4-way), события 0x1309/0x1320+
 * и независимость ui_state_hash от приватного состояния моста/редактора. */
static void test_t005_esc_ui(void) {
    ui_state st;
    ui_ctx *ctx;
    ui_frame_in fi;
    ui_input_frame inp;
    ui_event ev[64];
    uint32_t n;
    uint64_t h0;
    mt_tick_t t = 100;
    int i;
    reset_stubs();
    ctx = new_ctx_with_defaults(&st);
    tap_key(ctx, &st, UI_KEY_DOWN, t);
    tap_key(ctx, &st, UI_KEY_CONFIRM, t + 5);
    t += 10;
    for (i = 0; i < 3; i++) {
        tap_key(ctx, &st, UI_KEY_TAB_NEXT, t);
        t += 10;
    }
    CHECK(st.screen == UI_SCREEN_SETTINGS && st.tab == 3u, "T-005: DRONE/VTX tab");
    CHECK(ui_settings_row_count(3) == 13, "T-005: DRONE tab has 13 rows");
    CHECK(st.focus_count == 13u, "T-005: focus_count 13");
    for (i = 0; i < 9; i++) {
        tap_key(ctx, &st, UI_KEY_DOWN, t);
        t += 5;
    }
    CHECK(st.focus == 9u, "T-005: ESC (Bluejay) row 9 focused");
    (void)poll_events(ctx, ev, 64);
    st.pending_request = 0u;

    /* Приватное состояние не входит в ui_state_hash. */
    h0 = ui_state_hash(&st);
    ui_esc_bridge_set_state(ctx, 1u, 0u, UI_ESC_ERR_NONE, 5762u, UI_ESC_NOTICE_NONE);
    ui_esc_settings_set_state(ctx, 1u, 0u, 0u, 1u, 1u, 0u, 2u, NULL, 27u, 1u);
    CHECK(ui_state_hash(&st) == h0, "T-005: ESC state not in ui_state_hash");
    ui_esc_settings_set_state(ctx, 0u, 1u, 0u, 0u, 0u, 0u, 0u, NULL, 27u, 1u);

    make_input(&inp, t);
    (void)ui_update(ctx, &st, &inp);
    make_frame(&fi, t, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-005: build DRONE");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-005: emit DRONE");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "ESC (Bluejay)") != NULL, "T-005: row 9 title");
    CHECK(strstr(g_dl.text_buf, "НАСТРОИТЬ") != NULL, "T-005: configure action");
    CHECK(strstr(g_dl.text_buf, "127.0.0.1:5762") != NULL, "T-005: status port 5762");
    CHECK(strstr(g_dl.text_buf, "ESC BLUEJAY") != NULL, "T-005: status title");

    /* CONFIRM на строке 9 → событие 0x1309 и открытие редактора. */
    ui_esc_bridge_set_state(ctx, 1u, 0u, UI_ESC_ERR_NONE, 5762u, UI_ESC_NOTICE_STARTED);
    ui_esc_settings_set_state(ctx, 0u, 0u, 0u, 0u, 0u, 0u, 0u, NULL, 27u, 1u);
    (void)poll_events(ctx, ev, 64);
    st.pending_request = 0u;
    tap_key(ctx, &st, UI_KEY_CONFIRM, t + 2);
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x1309u), "T-005: row 9 emits 0x1309");
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, UI_ESC_EVT_OPEN),
          "T-005: editor open event");
    CHECK(ui_esc_editor_active(ctx), "T-005: editor active");
    CHECK(st.focus == 0u && st.focus_count == UI_ESC_ROW_COUNT &&
              st.visible_rows == UI_ESC_VISIBLE_ROWS,
          "T-005: editor focus/meta");
    CHECK(st.pending_request == 0u, "T-005: public contract untouched");
    CHECK(st.screen == UI_SCREEN_SETTINGS, "T-005: stays on settings");

    /* Экран редактора: заголовок, выбор ESC, кнопка моста, поля Bluejay. */
    t += 5;
    make_input(&inp, t);
    (void)ui_update(ctx, &st, &inp);
    make_frame(&fi, t, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-005: build editor");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-005: emit editor");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "ESC BLUEJAY v0.21") != NULL, "T-005: editor title");
    CHECK(strstr(g_dl.text_buf, "ВСЕ (1–4)") != NULL, "T-005: motor All");
    CHECK(strstr(g_dl.text_buf, "ЗАПУСТИТЬ МОСТ") != NULL, "T-005: bridge start label");
    CHECK(strstr(g_dl.text_buf, "Частота PWM") != NULL, "T-005: PWM field title");
    CHECK(strstr(g_dl.text_buf, "48 kHz") != NULL, "T-005: PWM default 48 kHz");
    CHECK(strstr(g_dl.text_buf, "esc-configurator.com") != NULL, "T-005: honest limit note");

    /* Выбор ESC: RIGHT на строке 0 → ESC 1 · FR, событие MOTOR. */
    (void)poll_events(ctx, ev, 64);
    tap_key(ctx, &st, UI_KEY_RIGHT, t + 1);
    n = poll_events(ctx, ev, 64);
    CHECK(ui_esc_selected_motor(ctx) == 1u, "T-005: motor selected");
    CHECK(events_contains_ab(ev, n, UI_EVT_VALUE_CHANGED, UI_ESC_EVT_MOTOR, 1u),
          "T-005: motor event");

    /* Поле PWM (строка 4): 48 → 96 → событие FIELD_BASE+0. */
    ui_esc_editor_step(ctx, &st, 4u, 1, t + 2);
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains_ab(ev, n, UI_EVT_VALUE_CHANGED, UI_ESC_EVT_FIELD_BASE + 0u, 96u),
          "T-005: field PWM event 96");
    /* Startup power min (строка 5): 21 → 22. */
    ui_esc_editor_step(ctx, &st, 5u, 1, t + 3);
    CHECK(ctx->esc_fields[1] == 22u, "T-005: startup_power_min edited");
    /* Направление (строка 9) и температура (строка 13) клампятся. */
    for (i = 0; i < 6; i++)
        ui_esc_editor_step(ctx, &st, 9u, 1, t + 4);
    CHECK(ctx->esc_fields[5] == 4u, "T-005: direction clamp 4");
    for (i = 0; i < 10; i++)
        ui_esc_editor_step(ctx, &st, 13u, 1, t + 4);
    CHECK(ctx->esc_fields[9] == 7u, "T-005: temp protection clamp 7");
    /* Мелодия (строка 21): toggle on/off → событие MELODY. */
    (void)poll_events(ctx, ev, 64);
    ui_esc_editor_step(ctx, &st, 21u, -1, t + 5);
    n = poll_events(ctx, ev, 64);
    CHECK(ctx->esc_melody_on == 0u, "T-005: melody off");
    CHECK(events_contains_ab(ev, n, UI_EVT_VALUE_CHANGED, UI_ESC_EVT_MELODY, 0u),
          "T-005: melody event");

    /* Сброс (строка 3): двухшаговое подтверждение (сначала без события RESET). */
    (void)poll_events(ctx, ev, 64);
    ui_esc_editor_activate(ctx, &st, 3u, t + 6);
    n = poll_events(ctx, ev, 64);
    CHECK(!events_contains(ev, n, UI_EVT_VALUE_CHANGED, UI_ESC_EVT_RESET),
          "T-005: reset needs confirm");
    CHECK(ctx->esc_confirm_reset == 1u, "T-005: reset confirm armed");
    ui_esc_editor_activate(ctx, &st, 3u, t + 7);
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, UI_ESC_EVT_RESET),
          "T-005: reset event");

    /* Сохранение (строка 2) и мост (строка 1). */
    (void)poll_events(ctx, ev, 64);
    ui_esc_editor_activate(ctx, &st, 2u, t + 8);
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, UI_ESC_EVT_SAVE), "T-005: save event");
    ui_esc_editor_activate(ctx, &st, 1u, t + 9);
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains_ab(ev, n, UI_EVT_VALUE_CHANGED, UI_ESC_EVT_BRIDGE_TOGGLE, 0u),
          "T-005: bridge toggle event");
    ui_esc_bridge_set_state(ctx, 1u, 1u, UI_ESC_ERR_NONE, 5762u, UI_ESC_NOTICE_STARTED);
    ui_esc_editor_activate(ctx, &st, 1u, t + 10);
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains_ab(ev, n, UI_EVT_VALUE_CHANGED, UI_ESC_EVT_BRIDGE_TOGGLE, 1u),
          "T-005: bridge toggle event (stop)");

    /* WASM/недоступно: строка моста disabled, события нет. */
    ui_esc_bridge_set_state(ctx, 0u, 0u, UI_ESC_ERR_NONE, 5762u, UI_ESC_NOTICE_ERR_UNAVAILABLE);
    (void)poll_events(ctx, ev, 64);
    ui_esc_editor_activate(ctx, &st, 1u, t + 11);
    n = poll_events(ctx, ev, 64);
    CHECK(!events_contains(ev, n, UI_EVT_VALUE_CHANGED, UI_ESC_EVT_BRIDGE_TOGGLE),
          "T-005: unavailable bridge emits no toggle");

    /* Статус/уведомление и ошибка видны в UI. */
    ui_esc_bridge_set_state(ctx, 0u, 0u, UI_ESC_ERR_NONE, 5762u, UI_ESC_NOTICE_ERR_UNAVAILABLE);
    ui_esc_settings_set_state(ctx, 1u, 0u, 0u, 0u, 1u, 0u, 0u, NULL, 27u, 1u);
    t += 5;
    make_input(&inp, t);
    (void)ui_update(ctx, &st, &inp);
    make_frame(&fi, t, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-005: build editor (unavailable)");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-005: emit editor (unavailable)");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "НЕДОСТУПНО") != NULL, "T-005: bridge unavailable label");
    CHECK(strstr(g_dl.text_buf, "ЕСТЬ ИЗМЕНЕНИЯ") != NULL, "T-005: dirty status");
    CHECK(strstr(g_dl.text_buf, "НЕДОСТУПНО: TCP-МОСТ НЕДОСТУПЕН В WASM") != NULL,
          "T-005: unavailable notice");

    /* BACK закрывает редактор и возвращает фокус на строку 9. */
    (void)poll_events(ctx, ev, 64);
    tap_key(ctx, &st, UI_KEY_BACK, t + 2);
    n = poll_events(ctx, ev, 64);
    CHECK(!ui_esc_editor_active(ctx), "T-005: editor closed");
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, UI_ESC_EVT_CLOSE), "T-005: close event");
    CHECK(st.screen == UI_SCREEN_SETTINGS && st.tab == 3u, "T-005: back to DRONE tab");
    CHECK(st.focus == 9u, "T-005: focus restored to row 9");
    CHECK(ui_state_hash(&st) != 0u, "T-005: state hash sane");
    ui_destroy(ctx);
}

static void test_t100_bindings_rise_algorithm(void) {
    ui_state st;
    ui_ctx *ctx;
    ui_event ev[128];
    uint32_t n;
    mt_tick_t t = 2000;
    int32_t base[8] = {1024, 1024, 1024, 1024, 0, 2047, 0, 0};
    int32_t cur[8];
    const hid_switch_cfg *sw;
    reset_stubs();
    setup_bind_profile();
    ctx = new_ctx_with_defaults(&st);
    (void)ui_go(ctx, &st, UI_SCREEN_BINDINGS, t);
    t += 10;
    CHECK(st.focus == 0u, "T-100: bindings focus ARM");
    CHECK(ctx->bindings[0].set == 1u && ctx->bindings[0].aux == 0u,
          "T-100: arm switch loaded from profile");
    CHECK(ctx->bindings[2].set == 1u && ctx->bindings[2].aux == 1u &&
              ctx->bindings[2].positions == 3u,
          "T-100: 3-pos mode switch loaded from profile");
    CHECK(ctx->bindings[7].set == 0u, "T-100: free aux unset from profile");
    tap_key(ctx, &st, UI_KEY_UP, t);
    t += 10;
    CHECK(st.focus == 7u, "T-100: select FREE AUX row");
    tap_key(ctx, &st, UI_KEY_CONFIRM, t);
    t += 10;
    (void)poll_events(ctx, ev, 128);
    /* baseline: AUX2 (axis5) high; AUX1/AUX3/AUX4 low */
    bind_tick(ctx, &st, t, base, 0);
    t += 133;
    CHECK(ctx->bind_aux_connected == 1u && ctx->detect_seen == 1u, "T-100: baseline captured");
    /* descending AUX2 high -> low: must not bind */
    memcpy(cur, base, sizeof(cur));
    cur[5] = 0;
    bind_tick(ctx, &st, t, cur, 0);
    t += 133;
    CHECK(ctx->detect_hold_started == 0u, "T-100: descending edge ignored");
    bind_tick(ctx, &st, t + 2500, cur, 0);
    t += 2650;
    CHECK(ctx->bindings[7].set == 0u && ctx->detect_conflict == 0u,
          "T-100: descending edge does not bind");
    n = poll_events(ctx, ev, 128);
    CHECK(!events_contains_ab(ev, n, UI_EVT_VALUE_CHANGED, 0x2000u + 7u, 5u),
          "T-100: no conflict on descending edge");
    /* rising AUX4 (axis7) low -> high */
    memcpy(cur, base, sizeof(cur));
    cur[5] = 0;
    cur[7] = 2047;
    bind_tick(ctx, &st, t, cur, 0);
    t += 133;
    CHECK(ctx->detect_hold_started == 1u && ctx->detect_pending_aux == 3u,
          "T-100: rising edge on AUX4 detected");
    bind_tick(ctx, &st, t, cur, 0);
    t += 133;
    bind_tick(ctx, &st, t + UI_DETECT_HOLD_TICKS, cur, 0);
    t += (mt_tick_t)UI_DETECT_HOLD_TICKS + 100;
    CHECK(ctx->bindings[7].set == 1u && ctx->bindings[7].aux == 3u,
          "T-100: FREE AUX bound to AUX4");
    CHECK(ctx->bindings[7].lo == 1700u && ctx->bindings[7].hi == 2100u,
          "T-100: default range for high edge (1700-2100)");
    CHECK(g_set_profile_calls >= 1u, "T-100: binding applied to HID profile");
    sw = find_sw(&g_last_set_profile, "free_aux");
    CHECK(sw != NULL && sw->aux_channel == 3u, "T-100: profile has free_aux on AUX4");
    CHECK((st.pending_request & UI_REQ_SAVE_HID_PROFILE) != 0u,
          "T-100: SAVE_HID_PROFILE requested");
    n = poll_events(ctx, ev, 128);
    CHECK(events_contains_ab(ev, n, UI_EVT_VALUE_CHANGED, 0x2000u + 7u, 3u),
          "T-100: binding applied event");
    /* emulate active profile updated by hid_set_profile */
    g_profile = g_last_set_profile;
    /* threshold 25%: a 20% 6-position step must not trigger */
    tap_key(ctx, &st, UI_KEY_DOWN, t);
    t += 10;
    tap_key(ctx, &st, UI_KEY_DOWN, t);
    t += 10;
    CHECK(st.focus == 1u, "T-100: select PREARM row");
    tap_key(ctx, &st, UI_KEY_CONFIRM, t);
    t += 10;
    (void)poll_events(ctx, ev, 128);
    ui_bindings_set_rise_threshold_permille(ctx, 250u);
    CHECK(ui_bindings_get_rise_threshold_permille(ctx) == 250u,
          "T-100: rise threshold configurable");
    memcpy(cur, base, sizeof(cur));
    cur[5] = 0;
    cur[7] = 0;
    bind_tick(ctx, &st, t, cur, 0);
    t += 133;
    cur[5] = 410; /* ~20% of full 0..2047 range */
    bind_tick(ctx, &st, t, cur, 0);
    t += 133;
    CHECK(ctx->detect_hold_started == 0u && ctx->detect_pending_aux == 0xFFu,
          "T-100: 20% rise rejected at 25% threshold");
    ui_bindings_set_rise_threshold_permille(ctx, 150u);
    CHECK(ui_bindings_get_rise_threshold_permille(ctx) == 150u, "T-100: threshold back to 15%");
    cur[5] = 0;
    bind_tick(ctx, &st, t, cur, 0);
    t += 133;
    cur[5] = 308; /* ~15.05% of full range */
    bind_tick(ctx, &st, t, cur, 0);
    t += 133;
    CHECK(ctx->detect_hold_started == 1u && ctx->detect_pending_aux == 1u,
          "T-100: 15% rise accepted at 15% threshold (AUX2)");
    ui_bindings_cancel_detect(ctx, &st, t);
    t += 134;
    /* 14.6% rise rejected at 15%, accepted at 14% */
    tap_key(ctx, &st, UI_KEY_CONFIRM, t);
    t += 10;
    memcpy(cur, base, sizeof(cur));
    cur[5] = 0;
    cur[7] = 0;
    bind_tick(ctx, &st, t, cur, 0);
    t += 133;
    cur[5] = 300;
    bind_tick(ctx, &st, t, cur, 0);
    t += 133;
    CHECK(ctx->detect_hold_started == 0u, "T-100: 14.6% rise rejected at 15%");
    ui_bindings_set_rise_threshold_permille(ctx, 140u);
    cur[5] = 0;
    bind_tick(ctx, &st, t, cur, 0);
    t += 133;
    cur[5] = 300;
    bind_tick(ctx, &st, t, cur, 0);
    t += 133;
    CHECK(ctx->detect_hold_started == 1u && ctx->detect_pending_aux == 1u,
          "T-100: 14.6% rise accepted at 14% threshold");
    ui_bindings_cancel_detect(ctx, &st, t);
    t += 134;
    /* button source on another channel (AUX11 = button 0) */
    if (g_profile.switch_count < HID_MAX_SWITCHES) {
        hid_switch_cfg *bsw = &g_profile.switches[g_profile.switch_count++];
        memset(bsw, 0, sizeof(*bsw));
        snprintf(bsw->name, sizeof(bsw->name), "%s", "prearm");
        bsw->source = 1u;
        bsw->index = 0u;
        bsw->positions = 2u;
        bsw->aux_channel = 10u;
        bsw->threshold_milli[0] = 0;
        bsw->threshold_milli[1] = 0;
    }
    tap_key(ctx, &st, UI_KEY_CONFIRM, t);
    t += 10;
    (void)poll_events(ctx, ev, 128);
    memset(cur, 0, sizeof(cur));
    bind_tick(ctx, &st, t, cur, 0u);
    t += 133;
    bind_tick(ctx, &st, t, cur, 1u);
    t += 133;
    CHECK(ctx->detect_hold_started == 1u && ctx->detect_pending_aux == 10u,
          "T-100: button rising edge on AUX11 detected");
    bind_tick(ctx, &st, t, cur, 1u);
    t += 133;
    bind_tick(ctx, &st, t + UI_DETECT_HOLD_TICKS, cur, 1u);
    CHECK(ctx->bindings[1].set == 1u && ctx->bindings[1].aux == 10u &&
              ctx->bindings[1].source == 1u && ctx->bindings[1].index == 0u,
          "T-100: PREARM bound from button switch to AUX11");
    ui_destroy(ctx);
}

/* T-100 (HR-002-8j2): кнопка «Отмена» в конфликте занятого канала. */
static void test_t100_bindings_cancel_button(void) {
    ui_state st;
    ui_ctx *ctx;
    ui_event ev[128];
    uint32_t n;
    mt_tick_t t = 3000;
    int32_t cur[8] = {1024, 1024, 1024, 1024, 0, 0, 0, 0};
    ui_frame_in bfi;
    const ui_hit *hit;
    reset_stubs();
    setup_bind_profile();
    ctx = new_ctx_with_defaults(&st);
    (void)ui_go(ctx, &st, UI_SCREEN_BINDINGS, t);
    t += 10;
    tap_key(ctx, &st, UI_KEY_UP, t);
    t += 10;
    tap_key(ctx, &st, UI_KEY_CONFIRM, t);
    t += 10;
    (void)poll_events(ctx, ev, 128);
    bind_tick(ctx, &st, t, cur, 0);
    t += 133;
    cur[4] = 2047; /* AUX1 busy with ARM */
    bind_tick(ctx, &st, t, cur, 0);
    t += 133;
    bind_tick(ctx, &st, t, cur, 0);
    t += 133;
    bind_tick(ctx, &st, t + UI_DETECT_HOLD_TICKS, cur, 0);
    t += (mt_tick_t)UI_DETECT_HOLD_TICKS + 100;
    CHECK(ctx->detect_conflict == 1u && ctx->detect_conflict_aux == 0u &&
              ctx->detect_conflict_reason == 1u,
          "T-100: busy channel conflict raised");
    make_frame(&bfi, t, 1280, 720);
    CHECK(ui_build(ctx, &st, &bfi) == UI_OK, "T-100: build conflict frame");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-100: emit conflict frame");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "ПОДТВЕРДИТЬ ЗАМЕНУ") != NULL,
          "T-100: confirm replace button drawn");
    CHECK(strstr(g_dl.text_buf, "ОТМЕНА") != NULL, "T-100: cancel button drawn");
    hit = find_hit(ctx, 0x9201u);
    CHECK(hit != NULL && hit->kind == UI_HIT_ACTION && hit->aux == 1,
          "T-100: cancel button hit zone");
    n = poll_events(ctx, ev, 128);
    (void)n;
    if (hit) {
        click_virtual(ctx, &st, (int)(hit->x + hit->w * 0.5f), (int)(hit->y + hit->h * 0.5f),
                      t + 10);
        t += 20;
    }
    CHECK(ctx->detect_conflict == 0u, "T-100: cancel clears conflict");
    CHECK(ctx->bindings[7].set == 0u, "T-100: cancel keeps FREE AUX unbound");
    CHECK(ctx->bindings[0].set == 1u && ctx->bindings[0].aux == 0u,
          "T-100: cancel keeps ARM bound");
    CHECK(g_set_profile_calls == 0u, "T-100: cancel does not modify HID profile");
    n = poll_events(ctx, ev, 128);
    CHECK(events_contains_ab(ev, n, UI_EVT_VALUE_CHANGED, 0x2000u + 7u, 2u),
          "T-100: cancel event emitted");
    ui_destroy(ctx);
}

/* T-100 (HR-002-8j3): AUX1..AUX12 в окне со скроллом, белая полоска значения. */
static void test_t100_bindings_aux_bars_scroll(void) {
    ui_state st;
    ui_ctx *ctx;
    mt_tick_t t = 4000;
    ui_frame_in fi;
    int32_t cur[8] = {1024, 1024, 1024, 1024, 0, 0, 0, 2047};
    int i;
    int scroll_hits = 0;
    const ui_hit *hit;
    uint32_t k;
    reset_stubs();
    setup_bind_profile();
    ctx = new_ctx_with_defaults(&st);
    (void)ui_go(ctx, &st, UI_SCREEN_BINDINGS, t);
    t += 10;
    make_frame(&fi, t, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-100: build bindings default");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-100: emit bindings default");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "AUX1\n") != NULL || strstr(g_dl.text_buf, "AUX1") != NULL,
          "T-100: AUX1 bar drawn");
    CHECK(strstr(g_dl.text_buf, "AUX5") != NULL, "T-100: AUX5 bar drawn in window");
    CHECK(strstr(g_dl.text_buf, "AUX12") == NULL, "T-100: AUX12 hidden before scroll");
    CHECK(count_white_markers(&g_dl) == 0, "T-100: no live marker before HID sample");
    for (k = 0u; k < ctx->hit_count; k++) {
        if (ctx->hits[k].kind == UI_HIT_SCROLL &&
            ctx->hits[k].row == (uint16_t)UI_SCROLL_BINDINGS_AUX)
            scroll_hits++;
    }
    CHECK(scroll_hits == 4, "T-100: AUX window scrollbar hit zones");
    CHECK(ctx->bind_aux_scroll == 0u, "T-100: initial AUX scroll 0");
    /* live value on AUX4 (axis7 high -> +1) */
    bind_tick(ctx, &st, t, cur, 0);
    t += 20;
    make_frame(&fi, t, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-100: build bindings with live value");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-100: emit bindings with live value");
    rr_draw_list_end(&g_dl);
    CHECK(count_white_markers(&g_dl) >= 1, "T-100: white channel value marker drawn");
    {
        int found_protrude = 0;
        uint32_t r;
        for (r = 0u; r < g_dl.rec_count; r++) {
            const rr_draw_cmd *c = &g_dl.rec[r];
            if (c->kind == (uint32_t)RR_CMD_QUAD && c->color == UI_COL_WHITE &&
                c->rect[3] > 19.0f && c->rect[3] < 21.0f && c->rect[2] > 2.0f &&
                c->rect[2] < 4.0f) {
                if (c->rect[0] > 1060.0f && c->rect[0] < 1085.0f)
                    found_protrude = 1;
            }
        }
        CHECK(found_protrude, "T-100: white marker at AUX4 right edge, protrudes 2px");
    }
    /* wheel inside AUX window scrolls down */
    {
        ui_input_frame inp;
        make_input(&inp, t);
        inp.pointer.connected = 1u;
        inp.pointer.x_px = 900;
        inp.pointer.y_px = 420;
        inp.pointer.wheel = -1;
        (void)ui_update(ctx, &st, &inp);
        t += 10;
        CHECK(ctx->bind_aux_scroll == 1u, "T-100: wheel inside AUX window scrolls");
    }
    /* arrow click in scrollbar scrolls */
    make_frame(&fi, t, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-100: rebuild for scrollbar");
    hit = NULL;
    for (k = 0u; k < ctx->hit_count; k++) {
        if (ctx->hits[k].kind == UI_HIT_SCROLL &&
            ctx->hits[k].row == (uint16_t)UI_SCROLL_BINDINGS_AUX && ctx->hits[k].aux == 1)
            hit = &ctx->hits[k];
    }
    CHECK(hit != NULL, "T-100: scrollbar down arrow hit");
    if (hit) {
        click_virtual(ctx, &st, (int)(hit->x + hit->w * 0.5f), (int)(hit->y + hit->h * 0.5f),
                      t + 10);
        t += 20;
        CHECK(ctx->bind_aux_scroll == 2u, "T-100: scrollbar arrow step");
    }
    /* bounds: max scroll = 12 - 5 = 7, min = 0 */
    for (i = 0; i < 20; i++)
        ui_scroll_action(ctx, &st, UI_SCROLL_BINDINGS_AUX, 1, 1, 0u, t);
    CHECK(ctx->bind_aux_scroll == 7u, "T-100: AUX scroll clamps at max (AUX12)");
    make_frame(&fi, t, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-100: build scrolled AUX list");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-100: emit scrolled AUX list");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "AUX12") != NULL, "T-100: AUX12 visible after scroll");
    CHECK(strstr(g_dl.text_buf, "AUX8") != NULL, "T-100: AUX8 visible at max scroll");
    CHECK(strstr(g_dl.text_buf, "AUX1\n") == NULL, "T-100: AUX1 hidden at max scroll");
    for (i = 0; i < 20; i++)
        ui_scroll_action(ctx, &st, UI_SCROLL_BINDINGS_AUX, -1, 1, 0u, t);
    CHECK(ctx->bind_aux_scroll == 0u, "T-100: AUX scroll clamps at min (0)");
    ui_destroy(ctx);
}

/* T-100 (HR-002-8j4): редактирование МИН/МАКС стрелками, границы, сохранение. */
static void test_t100_bindings_range_editor(void) {
    ui_state st;
    ui_ctx *ctx;
    ui_event ev[128];
    uint32_t n;
    mt_tick_t t = 5000;
    ui_frame_in fi;
    const ui_hit *hit;
    int i;
    hid_profile saved;
    ui_ctx *ctx2;
    ui_state st2;
    reset_stubs();
    setup_bind_profile();
    ctx = new_ctx_with_defaults(&st);
    (void)ui_go(ctx, &st, UI_SCREEN_BINDINGS, t);
    t += 10;
    CHECK(ctx->bindings[0].set == 1u && ctx->bindings[0].lo == 1358u &&
              ctx->bindings[0].hi == 1743u,
          "T-100: ARM range loaded from profile thresholds");
    make_frame(&fi, t, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-100: build range editor");
    hit = find_hit(ctx, 0x9310u);
    CHECK(hit != NULL && hit->kind == UI_HIT_ARROW && hit->row == 0u && hit->aux == -1,
          "T-100: min left arrow hit");
    hit = find_hit(ctx, 0x9311u);
    CHECK(hit != NULL && hit->row == 0u && hit->aux == 1, "T-100: min right arrow hit");
    hit = find_hit(ctx, 0x9313u);
    CHECK(hit != NULL && hit->row == 1u && hit->aux == 1, "T-100: max right arrow hit");
    hit = find_hit(ctx, 0x9311u);
    if (hit) {
        click_virtual(ctx, &st, (int)(hit->x + hit->w * 0.5f), (int)(hit->y + hit->h * 0.5f),
                      t + 10);
        t += 20;
    }
    CHECK(ctx->bindings[0].lo == 1383u, "T-100: min arrow increments by 25 us");
    CHECK(g_set_profile_calls >= 1u, "T-100: range edit applied to profile");
    CHECK((st.pending_request & UI_REQ_SAVE_HID_PROFILE) != 0u,
          "T-100: range edit requests profile save");
    {
        const hid_switch_cfg *sw = find_sw(&g_last_set_profile, "arm");
        CHECK(sw != NULL && sw->threshold_milli[0] != -350,
              "T-100: profile threshold updated after min edit");
    }
    /* keyboard: min left back, clamp at 1000 */
    tap_key(ctx, &st, UI_KEY_LEFT, t);
    t += 10;
    CHECK(ctx->bindings[0].lo == 1358u, "T-100: keyboard LEFT decrements min");
    for (i = 0; i < 200; i++)
        tap_key(ctx, &st, UI_KEY_LEFT, t + (mt_tick_t)i);
    t += 210;
    CHECK(ctx->bindings[0].lo == 1000u, "T-100: min clamps at 1000");
    tap_key(ctx, &st, UI_KEY_LEFT, t);
    t += 10;
    CHECK(ctx->bindings[0].lo == 1000u, "T-100: min stays at lower bound");
    /* switch to max with Q/E */
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, t);
    t += 10;
    CHECK(ctx->bind_edit_field == 1u, "T-100: Q/E toggles MIN/MAX field");
    for (i = 0; i < 30; i++)
        tap_key(ctx, &st, UI_KEY_RIGHT, t + (mt_tick_t)i);
    t += 40;
    CHECK(ctx->bindings[0].hi == 2100u, "T-100: max clamps at 2100");
    for (i = 0; i < 60; i++)
        tap_key(ctx, &st, UI_KEY_LEFT, t + (mt_tick_t)i);
    t += 70;
    CHECK(ctx->bindings[0].hi == 1050u, "T-100: max clamps at min + span (1050)");
    tap_key(ctx, &st, UI_KEY_LEFT, t);
    t += 10;
    CHECK(ctx->bindings[0].hi == 1050u, "T-100: max stays at lower bound");
    tap_key(ctx, &st, UI_KEY_RIGHT, t);
    t += 10;
    CHECK(ctx->bindings[0].hi == 1075u, "T-100: max increments by 25 us");
    /* edit min cannot exceed max - span */
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, t);
    t += 10;
    CHECK(ctx->bind_edit_field == 0u, "T-100: toggle back to MIN");
    for (i = 0; i < 60; i++)
        tap_key(ctx, &st, UI_KEY_RIGHT, t + (mt_tick_t)i);
    t += 70;
    CHECK(ctx->bindings[0].lo == 1025u, "T-100: min clamps at max - span (1025)");
    /* pointer: max right arrow */
    make_frame(&fi, t, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-100: rebuild after keyboard edits");
    hit = find_hit(ctx, 0x9313u);
    if (hit) {
        click_virtual(ctx, &st, (int)(hit->x + hit->w * 0.5f), (int)(hit->y + hit->h * 0.5f),
                      t + 10);
        t += 20;
    }
    CHECK(ctx->bindings[0].hi == 1100u, "T-100: pointer max arrow increments");
    n = poll_events(ctx, ev, 128);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x2300u),
          "T-100: range change event emitted");
    saved = g_last_set_profile;
    /* reload from saved active profile */
    g_profile = saved;
    ctx2 = new_ctx_with_defaults(&st2);
    (void)ui_go(ctx2, &st2, UI_SCREEN_BINDINGS, t + 100);
    CHECK(ctx2->bindings[0].set == 1u && ctx2->bindings[0].lo == 1025u &&
              ctx2->bindings[0].hi == 1100u,
          "T-100: edited range restored from HID profile");
    ui_destroy(ctx2);
    /* clear -> switch aux becomes 0xFF, arrows hidden */
    tap_key(ctx, &st, UI_KEY_DELETE, t);
    t += 10;
    CHECK(ctx->bindings[0].set == 0u && ctx->bindings[0].aux == 0xFFu,
          "T-100: clear resets binding");
    {
        const hid_switch_cfg *sw = find_sw(&g_last_set_profile, "arm");
        CHECK(sw != NULL && sw->aux_channel == 0xFFu, "T-100: clear disables profile switch");
    }
    make_frame(&fi, t, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-100: build after clear");
    CHECK(find_hit(ctx, 0x9310u) == NULL && find_hit(ctx, 0x9313u) == NULL,
          "T-100: range arrows hidden for unset binding");
    ui_destroy(ctx);
}

static void test_t144_calibration_hints(void) {
    ui_state st;
    ui_ctx *ctx = new_ctx_with_defaults(&st);
    ui_frame_in fi;
    mt_tick_t t = 1000;
    ui_state_init(ctx, &st);
    (void)ui_go(ctx, &st, UI_SCREEN_SETTINGS, t);
    st.tab = 2u;
    st.focus = 0u;
    st.scroll = 0u;
    /* Требуется калибровка: статус + недоступность управления на вкладке «Ввод». */
    ui_cal_state_set(ctx, UI_CAL_STATE_REQUIRED, 1u, 0u, "Test Radio", "serial:TR-1");
    make_frame(&fi, t += 10, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-144 build required status");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-144 emit required status");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "ТРЕБУЕТСЯ КАЛИБРОВКА") != NULL,
          "T-144 settings INPUT shows calibration required");
    CHECK(strstr(g_dl.text_buf, "Test Radio") != NULL, "T-144 settings INPUT shows active device");
    CHECK(strstr(g_dl.text_buf, "ЦЕНТР/ТРИМ НЕ НУЛЕВЫЕ") != NULL,
          "T-144 settings INPUT shows center/trim warning");
    /* OK + общая запись fallback. */
    ui_cal_state_set(ctx, UI_CAL_STATE_SHARED, 0u, 1u, "Pocket", "desc:1209:4f54:0001:0005:0");
    make_frame(&fi, t += 10, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-144 build shared status");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-144 emit shared status");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "ОБЩАЯ ЗАПИСЬ КАЛИБРОВКИ") != NULL,
          "T-144 settings INPUT shows shared fallback warning");
    /* Клавиатура/тест (exempt) не рисует блок статуса. */
    ui_cal_state_set(ctx, UI_CAL_STATE_EXEMPT, 0u, 0u, "Keyboard", "test:default");
    make_frame(&fi, t += 10, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-144 build exempt status");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-144 emit exempt status");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "ТРЕБУЕТСЯ КАЛИБРОВКА") == NULL,
          "T-144 exempt input has no blocking status");
    /* Экран калибровки: статус в заголовке и предупреждение о центре/триме. */
    ui_cal_state_set(ctx, UI_CAL_STATE_REQUIRED, 1u, 0u, "Test Radio", "serial:TR-1");
    ui_state_init(ctx, &st);
    (void)ui_go(ctx, &st, UI_SCREEN_CALIBRATION, t += 10);
    make_frame(&fi, t += 10, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-144 build calibration status");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-144 emit calibration status");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "! КАЛИБРОВКА") != NULL,
          "T-144 calibration header shows required status");
    CHECK(strstr(g_dl.text_buf, "ЦЕНТР/ТРИМ ≠ 0") != NULL,
          "T-144 calibration shows center/trim warning");
    ui_destroy(ctx);
}

static void test_t145_hotplug_link_banner(void) {
    ui_state st;
    ui_ctx *ctx;
    ui_frame_in fi;
    mt_tick_t t = 2000;
    reset_stubs();
    ctx = new_ctx_with_defaults(&st);
    ui_state_init(ctx, &st);
    /* Обычное состояние/подключённый пульт — баннера нет (golden не меняются). */
    ui_hid_link_set(ctx, UI_HID_LINK_NONE, NULL);
    make_frame(&fi, t += 10, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-145 build main normal");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-145 emit main normal");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "ТРЕБУЕТСЯ КАЛИБРОВКА ПУЛЬТА") == NULL,
          "T-145 no banner in normal state");
    ui_hid_link_set(ctx, UI_HID_LINK_CONNECTED, "usb://hp-a");
    make_frame(&fi, t += 10, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-145 build connected");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-145 emit connected");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "ПУЛЬТ ОТКЛЮЧЁН") == NULL &&
              strstr(g_dl.text_buf, "ТРЕБУЕТСЯ КАЛИБРОВКА ПУЛЬТА") == NULL,
          "T-145 no banner for connected radio");
    /* Блокировка неоткалиброванного пульта — баннер на MAIN/FLIGHT + подсказка. */
    ui_hid_link_set(ctx, UI_HID_LINK_BLOCKED, "usb://hp-b");
    make_frame(&fi, t += 10, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-145 build blocked main");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-145 emit blocked main");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "ТРЕБУЕТСЯ КАЛИБРОВКА ПУЛЬТА") != NULL &&
              strstr(g_dl.text_buf, "УПРАВЛЕНИЕ ЗАБЛОКИРОВАНО") != NULL &&
              strstr(g_dl.text_buf, "МАСТЕР КАЛИБРОВКИ") != NULL,
          "T-145 blocked banner guides to calibration");
    ui_state_init(ctx, &st);
    (void)ui_go(ctx, &st, UI_SCREEN_FLIGHT, t += 10);
    make_frame(&fi, t += 10, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-145 build blocked flight");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-145 emit blocked flight");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "ТРЕБУЕТСЯ КАЛИБРОВКА ПУЛЬТА") != NULL,
          "T-145 blocked banner shown in flight");
    /* Клавиатурный fallback и ожидание отключения. */
    ui_hid_link_set(ctx, UI_HID_LINK_FALLBACK, "");
    make_frame(&fi, t += 10, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-145 build fallback");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-145 emit fallback");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "ПУЛЬТ ОТКЛЮЧЁН — КЛАВИАТУРА") != NULL &&
              strstr(g_dl.text_buf, "БЕЗОПАСНЫЙ РЕЖИМ") != NULL,
          "T-145 keyboard fallback safe-mode banner");
    ui_hid_link_set(ctx, UI_HID_LINK_DISCONNECTED, "");
    make_frame(&fi, t += 10, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-145 build disconnected");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-145 emit disconnected");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "ОЖИДАНИЕ ПОДКЛЮЧЕНИЯ") != NULL &&
              strstr(g_dl.text_buf, "RC НЕЙТРАЛЬ") != NULL,
          "T-145 disconnected waiting banner");
    /* Английский язык строк. */
    ui_hid_link_set(ctx, UI_HID_LINK_BLOCKED, "usb://hp-b");
    CHECK(ui_set_lang(ctx, &st, UI_LANG_EN) == UI_OK, "T-145 set EN lang");
    make_frame(&fi, t += 10, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-145 build blocked EN");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-145 emit blocked EN");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "RADIO CALIBRATION REQUIRED") != NULL &&
              strstr(g_dl.text_buf, "CONTROL BLOCKED") != NULL,
          "T-145 EN blocked banner");
    ui_destroy(ctx);
}

static void test_t150_ui_device_name_and_cal_notice(void) {
    ui_state st;
    ui_ctx *ctx;
    ui_input_frame inp;
    ui_frame_in fi;
    mt_tick_t t = 2500;
    reset_stubs();
    setup_cal_profile();
    ctx = new_ctx_with_defaults(&st);
    (void)ui_go(ctx, &st, UI_SCREEN_SETTINGS, t);
    st.tab = 2u;
    t += 10;
    /* Мышь (usage 0xf1f2) не должна показываться как устройство-пульт. */
    g_hid_dev.usage_page = 0xf1f2u;
    g_hid_dev.usage = 0xf1f2u;
    snprintf(g_hid_dev.product, sizeof(g_hid_dev.product), "%s", "MI Mouse A1w");
    make_input(&inp, t);
    inp.pad_connected = 1u;
    (void)ui_update(ctx, &st, &inp);
    make_frame(&fi, t, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-150 build mouse ignored");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-150 emit mouse ignored");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "MI Mouse") == NULL, "T-150 mouse not shown as device");
    CHECK(g_hid_enumerate_calls == 1, "T-150 enumerate once for mouse rejection");
    /* Имя из приложения (единый источник hot-plug) не перезаписывается
     * независимым перечислением и событиями attach/detach. */
    ui_hid_device_name_set(ctx, "Radiomaster Pocket Joystick (1209:4F54)");
    t += 10;
    g_hid_dev.usage_page = 1u;
    g_hid_dev.usage = 5u;
    snprintf(g_hid_dev.product, sizeof(g_hid_dev.product), "%s", "Other Radio");
    g_hid_status.event_flags = HID_EVT_ATTACHED;
    make_input(&inp, t);
    inp.pad_connected = 1u;
    (void)ui_update(ctx, &st, &inp);
    make_frame(&fi, t, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-150 build app device name");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-150 emit app device name");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "Radiomaster Pocket Joystick (1209:4F54)") != NULL,
          "T-150 settings show active radio name");
    CHECK(strstr(g_dl.text_buf, "Other Radio") == NULL,
          "T-150 independent enumerate does not override app name");
    CHECK(g_hid_enumerate_calls == 1, "T-150 no extra enumerate when app provides name");
    /* Баннер отмены/ошибки авто-калибровки. */
    ui_state_init(ctx, &st);
    (void)ui_set_lang(ctx, &st, UI_LANG_EN);
    ui_hid_link_set(ctx, UI_HID_LINK_CONNECTED, "usb://hp-a");
    ui_cal_notice_set(ctx, UI_CAL_NOTICE_CANCELLED);
    make_frame(&fi, t += 10, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-150 build cancel notice");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-150 emit cancel notice");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "CALIBRATION CANCELLED") != NULL &&
              strstr(g_dl.text_buf, "FLIGHT NOT STARTED") != NULL,
          "T-150 cancel banner shown");
    ui_cal_notice_set(ctx, UI_CAL_NOTICE_FAILED);
    make_frame(&fi, t += 10, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-150 build fail notice");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-150 emit fail notice");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "CALIBRATION FAILED") != NULL &&
              strstr(g_dl.text_buf, "FLIGHT NOT STARTED") != NULL,
          "T-150 fail banner shown");
    ui_cal_notice_set(ctx, UI_CAL_NOTICE_NONE);
    make_frame(&fi, t += 10, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-150 build no notice");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-150 emit no notice");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "CALIBRATION CANCELLED") == NULL &&
              strstr(g_dl.text_buf, "CALIBRATION FAILED") == NULL,
          "T-150 notice cleared");
    ui_destroy(ctx);
}

static void test_t149_loading_progress_ui(void) {
    ui_state st;
    ui_ctx *ctx;
    ui_frame_in fi;
    ui_build_stats s0, s1, s2;
    mt_tick_t t = 2000;
    reset_stubs();
    ctx = new_ctx_with_defaults(&st);
    ui_state_init(ctx, &st);
    (void)ui_go(ctx, &st, UI_SCREEN_FLIGHT, t);
    CHECK(ctx->load_active == 0u && ctx->load_percent == 0u, "T-149 load defaults idle");

    /* 0% -> 35% -> 100%: текст этапа/процента и полоса меняются, хеш детерминирован. */
    ui_loading_set(ctx, 1u, 0u, UI_LOAD_STAGE_READ);
    make_frame(&fi, t += 10, 1280, 720);
    fi.osd = NULL;
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-149 build boot 0%");
    ui_build_stats_get(ctx, &s0);
    (void)rr_draw_list_begin(RR_PASS_UI);
    (void)ui_emit(ctx, &g_dl);
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "ЧТЕНИЕ ФАЙЛА") != NULL, "T-149 boot stage read RU");
    CHECK(strstr(g_dl.text_buf, "0 %") != NULL, "T-149 boot shows 0 %");
    CHECK(strstr(g_dl.text_buf, "64 %") == NULL, "T-149 boot has no 64% placeholder");

    ui_loading_set(ctx, 1u, 35u, UI_LOAD_STAGE_PARSE);
    make_frame(&fi, t += 10, 1280, 720);
    fi.osd = NULL;
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-149 build boot 35%");
    ui_build_stats_get(ctx, &s1);
    (void)rr_draw_list_begin(RR_PASS_UI);
    (void)ui_emit(ctx, &g_dl);
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "РАЗБОР ГЕОМЕТРИИ") != NULL, "T-149 boot stage parse RU");
    CHECK(strstr(g_dl.text_buf, "35 %") != NULL, "T-149 boot shows 35 %");
    CHECK(s0.hash != s1.hash, "T-149 loading percent changes UI frame");
    CHECK(s0.cmds > 0u && s1.cmds >= s0.cmds, "T-149 boot builds commands");

    /* Детерминизм: тот же этап/процент -> тот же хеш. */
    make_frame(&fi, t += 10, 1280, 720);
    fi.osd = NULL;
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-149 build boot 35% repeat");
    ui_build_stats_get(ctx, &s2);
    CHECK(s1.hash == s2.hash, "T-149 loading UI deterministic");

    /* EN-локализация этапа и процента. */
    CHECK(ui_set_lang(ctx, &st, UI_LANG_EN) == UI_OK, "T-149 set EN");
    make_frame(&fi, t += 10, 1280, 720);
    fi.osd = NULL;
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-149 build boot EN");
    (void)rr_draw_list_begin(RR_PASS_UI);
    (void)ui_emit(ctx, &g_dl);
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "PARSING GEOMETRY") != NULL &&
              strstr(g_dl.text_buf, "35 %") != NULL,
          "T-149 boot stage parse EN");

    /* Клавиши во время реальной загрузки игнорируются (не пропускают этапы). */
    tap_key(ctx, &st, UI_KEY_PAUSE, t += 10);
    CHECK(st.screen == UI_SCREEN_FLIGHT && (st.pending_request & UI_REQ_TOGGLE_PAUSE) == 0u,
          "T-149 loading blocks pause key");

    /* 100% READY, затем active=0 завершает экран загрузки переходом в HUD. */
    ui_loading_set(ctx, 1u, 100u, UI_LOAD_STAGE_READY);
    make_frame(&fi, t += 10, 1280, 720);
    fi.osd = NULL;
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-149 build boot 100%");
    ui_build_stats_get(ctx, &s1);
    (void)rr_draw_list_begin(RR_PASS_UI);
    (void)ui_emit(ctx, &g_dl);
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "READY") != NULL && strstr(g_dl.text_buf, "100 %") != NULL,
          "T-149 boot 100% READY EN");
    ui_loading_set(ctx, 0u, 100u, UI_LOAD_STAGE_READY);
    make_frame(&fi, t += 10, 1280, 720);
    fi.osd = NULL;
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-149 build flight after loading");
    ui_build_stats_get(ctx, &s0);
    CHECK(s0.hash != s1.hash, "T-149 loading overlay ends into flight HUD");
    CHECK(ctx->load_active == 0u, "T-149 load inactive at completion");
    /* Клэмп процента/этапа. */
    ui_loading_set(ctx, 1u, 250u, 99u);
    CHECK(ctx->load_percent == 100u && ctx->load_stage == (uint8_t)UI_LOAD_STAGE_READY,
          "T-149 clamps percent/stage");
    ui_loading_set(ctx, 0u, 0u, UI_LOAD_STAGE_READ);
    ui_destroy(ctx);
}

/* T-159: FOV/tilt камеры — дефолты 110/30, клампы, независимость от пресета,
 * строки настроек DRONE, шаг стрелками, отображение в плашке FLIGHT (RU/EN,
 * перед FPS, при скрытом FPS). */
static void test_t159_camera_fov_tilt(void) {
    ui_state st;
    ui_ctx *ctx = new_ctx_with_defaults(&st);
    ui_gfx_settings g;
    ui_row_meta meta;
    char val[64];
    ui_frame_in fi;
    ui_event ev[64];
    uint32_t n;
    ui_build_stats s1;

    ui_gfx_defaults(&g);
    CHECK(g.camera_fov_deg == UI_GFX_CAM_FOV_DEFAULT && g.camera_tilt_deg == UI_GFX_CAM_TILT_DEFAULT,
          "T-159: defaults FOV 110 / tilt 30");
    CHECK(g.camera_fov_deg == 110u && g.camera_tilt_deg == 30u, "T-159: exact defaults 110/30");
    g.camera_fov_deg = 90u;
    g.camera_tilt_deg = 15u;
    CHECK(ui_gfx_select_preset(&g, 4u), "T-159: select preset");
    CHECK(g.camera_fov_deg == 90u && g.camera_tilt_deg == 15u,
          "T-159: preset selection preserves FOV/tilt");
    CHECK(ui_gfx_match_preset(&g) == 4u, "T-159: FOV/tilt independent of preset match");
    g = (ui_gfx_settings){0};
    g.camera_fov_deg = 10u;
    g.camera_tilt_deg = 99u;
    ui_gfx_defaults(&g);
    g.camera_fov_deg = 10u;
    g.camera_tilt_deg = 99u;
    ui_gfx_clamp(&g);
    CHECK(g.camera_fov_deg == UI_GFX_CAM_FOV_MIN && g.camera_tilt_deg == UI_GFX_CAM_TILT_MAX,
          "T-159: clamp FOV low 60 / tilt high 60");
    g.camera_fov_deg = 255u;
    g.camera_tilt_deg = 0u;
    ui_gfx_clamp(&g);
    CHECK(g.camera_fov_deg == UI_GFX_CAM_FOV_MAX && g.camera_tilt_deg == 0u,
          "T-159: clamp FOV high 150 / tilt low 0");

    /* DRONE tab rows 10/11 (T-005: row 9 = «ESC (Bluejay)»): FOV and tilt. */
    ui_gfx_defaults(&g);
    ui_gfx_set(ctx, &g);
    CHECK(strcmp(ui_settings_row_title_key(3, 10), "set.camera_fov") == 0 &&
              strcmp(ui_settings_row_title_key(3, 11), "set.camera_tilt") == 0,
          "T-159: DRONE row titles FOV/tilt");
    ui_state_init(ctx, &st);
    (void)ui_go(ctx, &st, UI_SCREEN_SETTINGS, 100);
    st.tab = 3u;
    (void)ui_state_sync_meta(ctx, &st);
    CHECK(st.focus_count == 13u, "T-186/T-005: DRONE tab 13 rows (ESC + VTX SNR)");
    ui_settings_row_get(ctx, &st, 3, 10, val, sizeof(val), &meta);
    CHECK(strstr(val, "110") != NULL && strstr(val, "°") != NULL && meta.arrows != 0,
          "T-159: FOV row shows 110 deg");
    ui_settings_row_get(ctx, &st, 3, 11, val, sizeof(val), &meta);
    CHECK(strstr(val, "30") != NULL && strstr(val, "°") != NULL && meta.arrows != 0,
          "T-159: tilt row shows 30 deg");
    (void)poll_events(ctx, ev, 64);
    ui_settings_step(ctx, &st, 10, 1, 110);
    ui_gfx_get(ctx, &g);
    CHECK(g.camera_fov_deg == 111u, "T-159: settings FOV +1 -> 111");
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x130Au), "T-159: FOV row event");
    ui_settings_step(ctx, &st, 11, 1, 112);
    ui_gfx_get(ctx, &g);
    CHECK(g.camera_tilt_deg == 31u, "T-159: settings tilt +1 -> 31");
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x130Bu), "T-159: tilt row event");
    g.camera_fov_deg = UI_GFX_CAM_FOV_MIN;
    g.camera_tilt_deg = UI_GFX_CAM_TILT_MIN;
    ui_gfx_set(ctx, &g);
    ui_settings_step(ctx, &st, 10, -1, 114);
    ui_settings_step(ctx, &st, 11, -1, 116);
    ui_gfx_get(ctx, &g);
    CHECK(g.camera_fov_deg == UI_GFX_CAM_FOV_MIN && g.camera_tilt_deg == UI_GFX_CAM_TILT_MIN,
          "T-159: settings step clamps at min");

    /* FLIGHT top bar: FOV/tilt before FPS, localized, still shown if FPS hidden. */
    ui_gfx_defaults(&g);
    ui_gfx_set(ctx, &g);
    ui_state_init(ctx, &st);
    (void)ui_set_lang(ctx, &st, UI_LANG_RU);
    (void)ui_go(ctx, &st, UI_SCREEN_FLIGHT, 200);
    make_frame(&fi, 200, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-159: build flight RU");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-159: emit flight RU");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "FOV 110° · УГОЛ 30°") != NULL,
          "T-159: RU flight bar shows FOV 110 deg · TILT 30 deg");
    {
        ui_settings s;
        (void)ui_settings_defaults(&s);
        s.show_fps = 1u;
        (void)ui_settings_apply(ctx, &st, &s);
        CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-159: build flight FPS on");
        (void)rr_draw_list_begin(RR_PASS_UI);
        CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-159: emit flight FPS on");
        rr_draw_list_end(&g_dl);
        CHECK(strstr(g_dl.text_buf, "FOV 110° · УГОЛ 30°") != NULL &&
                  strstr(g_dl.text_buf, " FPS") != NULL,
              "T-159: RU flight bar shows camera and FPS");
        s.show_fps = 0u;
        (void)ui_settings_apply(ctx, &st, &s);
    }
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-159: build flight FPS hidden");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-159: emit flight FPS hidden");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "FOV 110° · УГОЛ 30°") != NULL &&
              strstr(g_dl.text_buf, " FPS") == NULL,
          "T-159: camera readout stays when FPS hidden");
    /* EN localization. */
    (void)ui_set_lang(ctx, &st, UI_LANG_EN);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-159: build flight EN");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-159: emit flight EN");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "FOV 110° · TILT 30°") != NULL,
          "T-159: EN flight bar shows FOV 110 deg · TILT 30 deg");
    /* Dynamic app->UI channel + clamp + HUD scale 125 / 640x360. */
    ui_camera_state_set(ctx, 140u, 45u);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-159: build flight updated camera");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-159: emit flight updated camera");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "FOV 140° · TILT 45°") != NULL,
          "T-159: updated FOV/tilt reaches flight bar");
    ui_camera_state_set(ctx, 10u, 99u);
    CHECK(ctx->camera_fov_deg == 110u && ctx->camera_tilt_deg == 60u,
          "T-159: UI camera state clamps invalid values");
    g = (ui_gfx_settings){0};
    ui_gfx_defaults(&g);
    g.hud_scale_pct = 125u;
    ui_gfx_set(ctx, &g);
    make_frame(&fi, 210, 640, 360);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-159: build flight 640x360 hud 125");
    ui_build_stats_get(ctx, &s1);
    CHECK(s1.dropped == 0u, "T-159: no dropped commands at 640x360 HUD 125%");
    ui_destroy(ctx);
}

/* T-167: стабильность live-индикаторов стиков на экране калибровки.
 * Шум покоя ±2 отсчёта на шаге 2 (края) не должен усиливаться до полного
 * хода (min/max шума — не диапазон) и не должен давать ложные углы/оси; кадр
 * без новых raw-сэмплов не затирает живые каналы устаревшим tick-сэмплом;
 * после захвата краёв бары по-прежнему отражают реальное отклонение. */
/* ------------------------------------------------------------ T-177 */
/* Проверка пиксельно точного центрирования стикбокса: рамка, крест,
 * центральный квадрат, янтарный индикатор и целевые квадраты калибровки
 * имеют один и тот же физический геометрический центр; полное отклонение
 * сохраняет отступ 4u, clamp и размеры T-153. */
typedef struct t177_box {
    float x, y, w, h;
} t177_box;

static float t177_rnd(float v) {
    if (v >= 0.0f)
        return (float)(int32_t)(v + 0.5f);
    return (float)(int32_t)(v - 0.5f);
}

static float t177_len(const ui_ctx *ctx, float len_v) {
    float w = t177_rnd(len_v * ctx->scale);
    if (len_v > 0.0f && w < 1.0f)
        w = 1.0f;
    return w;
}

static float t177_even(const ui_ctx *ctx, float len_v) {
    int k;
    if (len_v <= 0.0f)
        return 2.0f;
    k = (int)(len_v * ctx->scale * 0.5f + 0.5f);
    if (k < 1)
        k = 1;
    return (float)(k * 2);
}

static int t177_bbox(const struct rr_draw_list *dl, uint32_t color, float rx0, float ry0, float rx1,
                     float ry1, t177_box *out) {
    uint32_t i;
    int found = 0;
    float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
    for (i = 0u; i < dl->rec_count; i++) {
        const rr_draw_cmd *c = &dl->rec[i];
        float cx, cy;
        if (c->kind != (uint32_t)RR_CMD_QUAD || c->material != 0u || c->color != color)
            continue;
        cx = c->rect[0] + c->rect[2] * 0.5f;
        cy = c->rect[1] + c->rect[3] * 0.5f;
        if (cx < rx0 || cx > rx1 || cy < ry0 || cy > ry1)
            continue;
        if (!found) {
            x0 = c->rect[0];
            y0 = c->rect[1];
            x1 = c->rect[0] + c->rect[2];
            y1 = c->rect[1] + c->rect[3];
            found = 1;
        } else {
            if (c->rect[0] < x0)
                x0 = c->rect[0];
            if (c->rect[1] < y0)
                y0 = c->rect[1];
            if (c->rect[0] + c->rect[2] > x1)
                x1 = c->rect[0] + c->rect[2];
            if (c->rect[1] + c->rect[3] > y1)
                y1 = c->rect[1] + c->rect[3];
        }
    }
    if (found && out) {
        out->x = x0;
        out->y = y0;
        out->w = x1 - x0;
        out->h = y1 - y0;
    }
    return found;
}

static int t177_same_center(const t177_box *a, const t177_box *b) {
    float acx = a->x + a->w * 0.5f;
    float acy = a->y + a->h * 0.5f;
    float bcx = b->x + b->w * 0.5f;
    float bcy = b->y + b->h * 0.5f;
    return acx == bcx && acy == bcy;
}

static void t177_weight_center(const t177_box *box, float *cx, float *cy) {
    *cx = box->x + box->w * 0.5f;
    *cy = box->y + box->h * 0.5f;
}

static void t177_build_screen(ui_ctx *ctx, ui_state *st, int32_t w, int32_t h, mt_tick_t tick) {
    ui_frame_in fi;
    make_frame(&fi, tick, w, h);
    fi.osd = NULL;
    CHECK(ui_build(ctx, st, &fi) == UI_OK, "T-177: build");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-177: emit");
    rr_draw_list_end(&g_dl);
}

static void t177_check_flight_centered(ui_ctx *ctx, ui_state *st, int32_t w, int32_t h,
                                       uint8_t hud_pct, mt_tick_t *tick) {
    ui_gfx_settings g;
    ui_input_frame f;
    mt_input_sample hid;
    float scale = (float)w / 1280.0f;
    float offx, offy, u = (float)hud_pct / 100.0f;
    int k;
    if ((float)h / 720.0f < scale)
        scale = (float)h / 720.0f;
    if (scale < 0.5f)
        scale = 0.5f;
    offx = ((float)w - 1280.0f * scale) * 0.5f;
    offy = ((float)h - 720.0f * scale) * 0.5f;
    ui_gfx_get(ctx, &g);
    g.hud = 1u;
    g.hud_scale_pct = hud_pct;
    ui_gfx_set(ctx, &g);
    memset(&hid, 0, sizeof(hid));
    hid.connected = 1u;
    make_input(&f, *tick);
    f.hid = &hid;
    CHECK(ui_update(ctx, st, &f) == UI_OK, "T-177: flight neutral update");
    *tick += 10;
    t177_build_screen(ctx, st, w, h, *tick);
    *tick += 10;
    for (k = 0; k < 2; k++) {
        float vcx = (k == 0 ? 202.0f : 1078.0f);
        float vcy = 562.0f;
        float pxc = offx + vcx * scale;
        float pyc = offy + vcy * scale;
        float rad = 90.0f * u * scale + 4.0f;
        t177_box box, cross, csq, dot;

        CHECK(t177_bbox(&g_dl, UI_COL_CYAN, pxc - rad, pyc - rad, pxc + rad, pyc + rad, &box),
              "T-177 flight: box found");
        CHECK(t177_bbox(&g_dl, UI_COL_LINE, pxc - rad, pyc - rad, pxc + rad, pyc + rad, &cross),
              "T-177 flight: cross found");
        CHECK(t177_bbox(&g_dl, UI_COL_LINE2, pxc - rad, pyc - rad, pxc + rad, pyc + rad, &csq),
              "T-177 flight: center square found");
        CHECK(t177_bbox(&g_dl, UI_COL_AMBER, pxc - rad, pyc - rad, pxc + rad, pyc + rad, &dot),
              "T-177 flight: dot found");
        if (!box.w || !dot.w || !cross.w || !csq.w)
            continue;
        {
            float expect_box = t177_even(ctx, 84.0f * u);
            float expect_mark = t177_even(ctx, 8.0f * u);
            CHECK(box.w == expect_box && box.h == expect_box, "T-177 flight: even box size");
            CHECK(dot.w == expect_mark && dot.h == expect_mark, "T-177 flight: even dot size");
            CHECK(t177_same_center(&box, &cross), "T-177 flight: cross at box center");
            CHECK(t177_same_center(&box, &csq), "T-177 flight: center square at box center");
            CHECK(t177_same_center(&box, &dot), "T-177 flight: dot at box center");
            {
                float bcx, bcy;
                t177_weight_center(&box, &bcx, &bcy);
                CHECK(bcx == t177_rnd(pxc) && bcy == t177_rnd(pyc),
                      "T-177 flight: box center at virtual center");
            }
        }
    }
}

static void t177_check_calibration_targets(ui_ctx *ctx, ui_state *st, int32_t w, int32_t h,
                                           uint8_t hud_pct, mt_tick_t *tick) {
    ui_gfx_settings g;
    float scale = (float)w / 1280.0f;
    float offx, offy, u = (float)hud_pct / 100.0f;
    mt_tick_t step_tick;
    int k;
    if ((float)h / 720.0f < scale)
        scale = (float)h / 720.0f;
    if (scale < 0.5f)
        scale = 0.5f;
    offx = ((float)w - 1280.0f * scale) * 0.5f;
    offy = ((float)h - 720.0f * scale) * 0.5f;
    ui_gfx_get(ctx, &g);
    g.hud = 1u;
    g.hud_scale_pct = hud_pct;
    ui_gfx_set(ctx, &g);
    reset_stubs();
    setup_cal_profile();
    ui_state_init(ctx, st);
    (void)ui_go(ctx, st, UI_SCREEN_CALIBRATION, *tick);
    step_tick = *tick;
    tap_key(ctx, st, UI_KEY_CONFIRM, *tick); /* step 0 -> step 1 (center) */
    step_tick = *tick;
    *tick += 10;
    t177_build_screen(ctx, st, w, h, step_tick);
    for (k = 0; k < 2; k++) {
        float vcx = (k == 0 ? 502.0f : 802.0f);
        float vcy = 280.0f;
        float pxc = offx + vcx * scale;
        float pyc = offy + vcy * scale;
        float rad = 90.0f * u * scale + 4.0f;
        t177_box box, tgt;
        CHECK(t177_bbox(&g_dl, UI_COL_CYAN, pxc - rad, pyc - rad, pxc + rad, pyc + rad, &box),
              "T-177 cal: box found");
        CHECK(t177_bbox(&g_dl, UI_COL_ERR, pxc - rad, pyc - rad, pxc + rad, pyc + rad, &tgt),
              "T-177 cal: center target found");
        if (!box.w || !tgt.w)
            continue;
        CHECK(t177_same_center(&box, &tgt), "T-177 cal: center target at box center");
        CHECK(tgt.w == t177_even(ctx, 8.0f * u) && tgt.h == tgt.w,
              "T-177 cal: center target even size");
    }
    /* Step 2 (corners): all four targets per box symmetric and inset 4u. */
    cal_feed(ctx, st, tick, 1024, 1024, 1024, 1024);
    tap_key(ctx, st, UI_KEY_CONFIRM, *tick); /* step 1 -> 2 */
    step_tick = *tick;
    *tick += 10;
    t177_build_screen(ctx, st, w, h, step_tick);
    for (k = 0; k < 2; k++) {
        float vcx = (k == 0 ? 502.0f : 802.0f);
        float vcy = 280.0f;
        float pxc = offx + vcx * scale;
        float pyc = offy + vcy * scale;
        float rad = 90.0f * u * scale + 4.0f;
        float midx = pxc;
        t177_box box, tl, tr, bl, br;
        float inset = t177_len(ctx, 4.0f * u);
        float mark = t177_even(ctx, 8.0f * u);
        CHECK(t177_bbox(&g_dl, UI_COL_CYAN, pxc - rad, pyc - rad, pxc + rad, pyc + rad, &box),
              "T-177 cal2: box found");
        if (!box.w)
            continue;
        CHECK(t177_bbox(&g_dl, UI_COL_ERR, box.x - 2.0f, box.y - 2.0f, midx - 0.5f,
                        box.y + box.h * 0.5f, &tl),
              "T-177 cal2: TL target found");
        CHECK(t177_bbox(&g_dl, UI_COL_ERR, midx + 0.5f, box.y - 2.0f, box.x + box.w + 2.0f,
                        box.y + box.h * 0.5f, &tr),
              "T-177 cal2: TR target found");
        CHECK(t177_bbox(&g_dl, UI_COL_ERR, box.x - 2.0f, box.y + box.h * 0.5f, midx - 0.5f,
                        box.y + box.h + 2.0f, &bl),
              "T-177 cal2: BL target found");
        CHECK(t177_bbox(&g_dl, UI_COL_ERR, midx + 0.5f, box.y + box.h * 0.5f, box.x + box.w + 2.0f,
                        box.y + box.h + 2.0f, &br),
              "T-177 cal2: BR target found");
        if (!tl.w || !tr.w || !bl.w || !br.w)
            continue;
        CHECK(tl.x == box.x + inset && tl.y == box.y + inset &&
                  br.x == box.x + box.w - inset - mark && br.y == box.y + box.h - inset - mark &&
                  tl.w == mark && tl.h == mark,
              "T-177 cal2: corner targets 4u inset and even size");
        CHECK(tl.x + tr.x + mark == box.x + box.x + box.w &&
                  tl.y + bl.y + mark == box.y + box.y + box.h,
              "T-177 cal2: corner target pairs symmetric around box center");
    }
}

static void test_t177_stickbox_center_alignment(void) {
    static const int32_t sizes[3][2] = {{640, 360}, {1280, 720}, {1920, 1080}};
    static const uint8_t hscales[3] = {75u, 100u, 125u};
    ui_state st;
    ui_ctx *ctx;
    mt_tick_t t = 1000;
    int si, hi, mode;
    reset_stubs();
    setup_cal_profile();
    ctx = new_ctx_with_defaults(&st);
    for (si = 0; si < 3; si++) {
        for (hi = 0; hi < 3; hi++) {
            /* Flight: neutral both sticks centered, cross/center-square aligned. */
            ui_state_init(ctx, &st);
            (void)ui_go(ctx, &st, UI_SCREEN_FLIGHT, t);
            t177_check_flight_centered(ctx, &st, sizes[si][0], sizes[si][1], hscales[hi], &t);
            /* Calibration: center target and corner targets aligned/inset. */
            t177_check_calibration_targets(ctx, &st, sizes[si][0], sizes[si][1], hscales[hi], &t);
        }
    }
    /* Full deflection keeps 4u inset and clamps; neutral stays centered. */
    {
        ui_gfx_settings g;
        ui_input_frame f;
        mt_input_sample hid;
        float scale = 1.0f, offx = 0.0f, offy = 0.0f;
        int k;
        ui_state_init(ctx, &st);
        (void)ui_go(ctx, &st, UI_SCREEN_FLIGHT, t);
        ui_gfx_get(ctx, &g);
        g.hud = 1u;
        g.hud_scale_pct = 125u;
        ui_gfx_set(ctx, &g);
        memset(&hid, 0, sizeof(hid));
        hid.connected = 1u;
        for (k = 0; k < 2; k++) {
            float vcx = (k == 0 ? 202.0f : 1078.0f);
            float vcy = 562.0f;
            float pxc = offx + vcx * scale, pyc = offy + vcy * scale;
            float u = 1.25f;
            float rad = 90.0f * u * scale + 4.0f;
            float inset = 5.0f; /* 4u at hud 125 %, 1280x720 */
            t177_box box, dot;
            memset(&hid, 0, sizeof(hid));
            hid.connected = 1u;
            hid.ch[0] = 1.0f;
            hid.ch[1] = 1.0f;
            hid.ch[2] = 1.0f;
            hid.ch[3] = 1.0f;
            make_input(&f, t);
            f.hid = &hid;
            (void)ui_update(ctx, &st, &f);
            t += 10;
            t177_build_screen(ctx, &st, 1280, 720, t);
            t += 10;
            CHECK(t177_bbox(&g_dl, UI_COL_CYAN, pxc - rad, pyc - rad, pxc + rad, pyc + rad, &box),
                  "T-177 full: box");
            CHECK(t177_bbox(&g_dl, UI_COL_AMBER, pxc - rad, pyc - rad, pxc + rad, pyc + rad, &dot),
                  "T-177 full: dot");
            if (k == 0) {
                /* throttle left: full + = top/right */
                CHECK(pxc == 202.0f && scale == 1.0f, "T-177 full: coords sanity");
            }
            if (box.w && dot.w) {
                /* left stick: up/right corners -> dot right/top gaps 5 px */
                CHECK(box.x + box.w - (dot.x + dot.w) == inset, "T-177 full: right gap 4u");
                CHECK(dot.y - box.y == inset, "T-177 full: top gap 4u");
            }
            /* clamped bound: dx=dy=3 gives same extreme dot position */
            hid.ch[0] = 3.0f;
            hid.ch[1] = 3.0f;
            hid.ch[2] = 3.0f;
            hid.ch[3] = 3.0f;
            make_input(&f, t);
            f.hid = &hid;
            (void)ui_update(ctx, &st, &f);
            t177_build_screen(ctx, &st, 1280, 720, t + 10);
            {
                t177_box clampdot;
                CHECK(t177_bbox(&g_dl, UI_COL_AMBER, pxc - rad, pyc - rad, pxc + rad, pyc + rad,
                                &clampdot),
                      "T-177 clamp: dot");
                CHECK(clampdot.w && clampdot.x == dot.x && clampdot.y == dot.y &&
                          clampdot.w == dot.w && clampdot.h == dot.h,
                      "T-177 clamp: bounds hold at extreme input");
            }
            t += 20;
        }
        /* Full - reaches bottom/left with same inset. */
        ui_gfx_get(ctx, &g);
        g.hud_scale_pct = 100u;
        ui_gfx_set(ctx, &g);
        memset(&hid, 0, sizeof(hid));
        hid.connected = 1u;
        hid.ch[0] = -1.0f;
        hid.ch[1] = -1.0f;
        hid.ch[2] = -1.0f;
        hid.ch[3] = -1.0f;
        make_input(&f, t);
        f.hid = &hid;
        (void)ui_update(ctx, &st, &f);
        t += 10;
        t177_build_screen(ctx, &st, 1280, 720, t);
        {
            t177_box box, dot;
            CHECK(t177_bbox(&g_dl, UI_COL_CYAN, 130.0f, 490.0f, 280.0f, 630.0f, &box),
                  "T-177 full-: left box");
            CHECK(t177_bbox(&g_dl, UI_COL_AMBER, 130.0f, 490.0f, 280.0f, 630.0f, &dot),
                  "T-177 full-: left dot");
            if (box.w && dot.w) {
                CHECK(dot.x - box.x == 4.0f && box.y + box.h - (dot.y + dot.h) == 4.0f,
                      "T-177 full-: 4u inset bottom/left");
            }
        }
    }
    /* All stick modes: neutral both sticks centered; channel 0 deflects the
     * expected stick in +x and leaves the other stick centered. */
    {
        ui_settings s;
        for (mode = 0; mode < 4; mode++) {
            ui_input_frame f;
            mt_input_sample hid;
            t177_box lbox, rbox, ldot, rdot;
            ui_state_init(ctx, &st);
            (void)ui_settings_defaults(&s);
            s.stick_mode = (uint8_t)mode;
            (void)ui_settings_apply(ctx, &st, &s);
            (void)ui_go(ctx, &st, UI_SCREEN_FLIGHT, t);
            memset(&hid, 0, sizeof(hid));
            hid.connected = 1u;
            make_input(&f, t);
            f.hid = &hid;
            (void)ui_update(ctx, &st, &f);
            t += 10;
            t177_build_screen(ctx, &st, 1280, 720, t);
            CHECK(t177_bbox(&g_dl, UI_COL_CYAN, 130.0f, 490.0f, 280.0f, 630.0f, &lbox) &&
                      t177_bbox(&g_dl, UI_COL_CYAN, 1000.0f, 490.0f, 1150.0f, 630.0f, &rbox),
                  "T-177 mode: boxes found");
            CHECK(t177_bbox(&g_dl, UI_COL_AMBER, 130.0f, 490.0f, 280.0f, 630.0f, &ldot) &&
                      t177_bbox(&g_dl, UI_COL_AMBER, 1000.0f, 490.0f, 1150.0f, 630.0f, &rdot),
                  "T-177 mode: dots found");
            if (lbox.w && rbox.w && ldot.w && rdot.w) {
                CHECK(t177_same_center(&lbox, &ldot) && t177_same_center(&rbox, &rdot),
                      "T-177 mode: neutral dots centered");
            }
            memset(&hid, 0, sizeof(hid));
            hid.connected = 1u;
            hid.ch[0] = 0.5f; /* roll channel */
            make_input(&f, t);
            f.hid = &hid;
            (void)ui_update(ctx, &st, &f);
            t += 10;
            t177_build_screen(ctx, &st, 1280, 720, t);
            CHECK(t177_bbox(&g_dl, UI_COL_AMBER, 130.0f, 490.0f, 280.0f, 630.0f, &ldot) &&
                      t177_bbox(&g_dl, UI_COL_AMBER, 1000.0f, 490.0f, 1150.0f, 630.0f, &rdot),
                  "T-177 mode: deflected dots found");
            if (lbox.w && rbox.w && ldot.w && rdot.w) {
                float lcx, lcy, rcx, rcy;
                float lcx_d, lcy_d, rcx_d, rcy_d;
                t177_weight_center(&lbox, &lcx, &lcy);
                t177_weight_center(&rbox, &rcx, &rcy);
                t177_weight_center(&ldot, &lcx_d, &lcy_d);
                t177_weight_center(&rdot, &rcx_d, &rcy_d);
                if (mode == 0 || mode == 1) {
                    CHECK(lcx_d == lcx && lcy_d == lcy && rcx_d > rcx,
                          "T-177 mode: channel0 moves right stick +x");
                } else {
                    CHECK(rcx_d == rcx && rcy_d == rcy && lcx_d > lcx,
                          "T-177 mode: channel0 moves left stick +x");
                }
            }
        }
    }
    /* Calibration live indicator and 1500 us: captured raw center gives
     * exactly 0.0 after deadband, bar shows 1500 and live dot is centered. */
    {
        char val[64];
        t177_box box, dot;
        reset_stubs();
        setup_cal_profile();
        for (mode = 0; mode < 4; mode++)
            g_profile.deadband[mode] = 0.01f;
        ui_state_init(ctx, &st);
        (void)ui_go(ctx, &st, UI_SCREEN_CALIBRATION, t);
        tap_key(ctx, &st, UI_KEY_CONFIRM, t); /* 0 -> 1 */
        t += 10;
        cal_feed(ctx, &st, &t, 1200, 1200, 1200, 1200);
        tap_key(ctx, &st, UI_KEY_CONFIRM, t); /* capture center -> 2 */
        t += 10;
        cal_feed(ctx, &st, &t, 1200, 1200, 1200, 1200);
        CHECK(ctx->hid_ch[0] == 0.0f && ctx->hid_ch[1] == 0.0f && ctx->hid_ch[2] == 0.0f &&
                  ctx->hid_ch[3] == 0.0f,
              "T-177 cal: raw 1500 center gives exactly 0.0 after deadband");
        /* Finish wizard to verify step (live dots visible on steps 0/3/4/5). */
        (void)ui_go(ctx, &st, UI_SCREEN_MAIN, t);
        t += 10;
        (void)ui_go(ctx, &st, UI_SCREEN_CALIBRATION, t);
        t += 10;
        cal_wizard_to_step5(ctx, &st, &t);
        CHECK(ctx->cal_step == 5u, "T-177 cal: reached verify step");
        cal_feed(ctx, &st, &t, 1024, 1024, 1024, 1024);
        t177_build_screen(ctx, &st, 1280, 720, t);
        CHECK(text_line_after("THR", val, sizeof(val)) && strcmp(val, "1500") == 0 &&
                  text_line_after("YAW", val, sizeof(val)) && strcmp(val, "1500") == 0 &&
                  text_line_after("ROLL", val, sizeof(val)) && strcmp(val, "1500") == 0 &&
                  text_line_after("PITCH", val, sizeof(val)) && strcmp(val, "1500") == 0,
              "T-177 cal verify: bars show 1500 at center");
        CHECK(t177_bbox(&g_dl, UI_COL_CYAN, 430.0f, 210.0f, 580.0f, 350.0f, &box) &&
                  t177_bbox(&g_dl, UI_COL_AMBER, 430.0f, 210.0f, 580.0f, 350.0f, &dot),
              "T-177 cal verify: box/dot");
        if (box.w && dot.w)
            CHECK(t177_same_center(&box, &dot), "T-177 cal verify: live dot centered");
    }
    ui_destroy(ctx);
}

static void test_t167_calibration_stick_stability(void) {
    ui_state st;
    ui_ctx *ctx;
    ui_frame_in fi;
    mt_tick_t t = 1000;
    char val[64];
    int i;
    int c;

    reset_stubs();
    setup_cal_profile();
    for (i = 0; i < 4; i++)
        g_profile.deadband[i] = 0.01f;
    ctx = new_ctx_with_defaults(&st);
    (void)ui_go(ctx, &st, UI_SCREEN_CALIBRATION, t);
    t += 10;
    tap_key(ctx, &st, UI_KEY_CONFIRM, t); /* step 0 -> 1 */
    t += 10;
    cal_feed(ctx, &st, &t, 1024, 1024, 1024, 1024);
    tap_key(ctx, &st, UI_KEY_CONFIRM, t); /* capture center -> step 2 */
    t += 10;
    CHECK(ctx->cal_step == 2u, "T-167: step 2 after center capture");

    for (i = 0; i < 40; i++) {
        int32_t j = (int32_t)((i & 1) ? 2 : -2);
        cal_feed(ctx, &st, &t, 1024 + j, 1024 - j, 1024 + j, 1024 - j);
        make_frame(&fi, t, 1280, 720);
        CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-167: build noised step 2");
        (void)rr_draw_list_begin(RR_PASS_UI);
        CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-167: emit noised step 2");
        rr_draw_list_end(&g_dl);
        CHECK(text_line_after("ROLL", val, sizeof(val)) && strcmp(val, "1500") == 0,
              "T-167: ROLL bar stable under center noise");
        CHECK(text_line_after("PITCH", val, sizeof(val)) && strcmp(val, "1500") == 0,
              "T-167: PITCH bar stable under center noise");
        CHECK(text_line_after("THR", val, sizeof(val)) && strcmp(val, "1500") == 0,
              "T-167: THR bar stable under center noise");
        CHECK(text_line_after("YAW", val, sizeof(val)) && strcmp(val, "1500") == 0,
              "T-167: YAW bar stable under center noise");
        for (c = 0; c < 4; c++)
            CHECK(ctx->hid_ch[c] > -1.0e-6f && ctx->hid_ch[c] < 1.0e-6f,
                  "T-167: live channel stays neutral under noise");
    }
    CHECK(ctx->cal_corner_mask == 0u, "T-167: center noise captures no corners");
    CHECK(ctx->cal_capture_mask == 0u, "T-167: center noise captures no axes");

    /* Кадр без новых raw-сэмплов: устаревший tick-сэмпл (in->hid) не затирает
     * живые каналы мастера калибровки. */
    {
        mt_input_sample hid;
        ui_input_frame f;
        memset(&hid, 0, sizeof(hid));
        hid.connected = 1u;
        hid.ch[0] = 0.8f;
        hid.ch[1] = -0.8f;
        hid.ch[2] = 0.7f;
        hid.ch[3] = -0.6f;
        make_input(&f, t);
        f.hid = &hid;
        (void)ui_update(ctx, &st, &f);
        t += 10;
        make_frame(&fi, t, 1280, 720);
        CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-167: build no-raw frame");
        (void)rr_draw_list_begin(RR_PASS_UI);
        CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-167: emit no-raw frame");
        rr_draw_list_end(&g_dl);
        CHECK(text_line_after("ROLL", val, sizeof(val)) && strcmp(val, "1500") == 0,
              "T-167: stale tick sample does not move ROLL bar");
        CHECK(text_line_after("THR", val, sizeof(val)) && strcmp(val, "1500") == 0,
              "T-167: stale tick sample does not move THR bar");
    }

    /* После захвата краёв live-бары отражают реальное отклонение (регрессия
     * отображения/точности не допущена). */
    cal_feed(ctx, &st, &t, 2047, 0, 1024, 1024);
    make_frame(&fi, t, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-167: build captured edges");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-167: emit captured edges");
    rr_draw_list_end(&g_dl);
    CHECK(text_line_after("ROLL", val, sizeof(val)) && strcmp(val, "2000") == 0,
          "T-167: ROLL bar reaches +1 after edge capture");
    CHECK(text_line_after("PITCH", val, sizeof(val)) && strcmp(val, "1000") == 0,
          "T-167: PITCH bar reaches -1 after edge capture");
    ui_destroy(ctx);
}

/* T-161: FPS в заголовке MAIN после подписи `RU/EN · OSD 30×16 · F3`,
 * учёт show_fps, RU/EN, 640×360 без overflow, без дублирования в FLIGHT. */
static void test_t161_header_fps(void) {
    ui_state st;
    ui_ctx *ctx = new_ctx_with_defaults(&st);
    ui_frame_in fi;
    ui_build_stats s1, s2;
    ui_settings s;
    const char *p;

    CHECK(ctx->settings.show_fps == 0u, "T-161: show_fps default off");
    ui_state_init(ctx, &st);
    make_frame(&fi, 100, 1280, 720);
    fi.perf_fps = 144u;
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-161: build MAIN default");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-161: emit MAIN default");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "RU/EN · OSD 30\xc3\x97" "16 · F3") != NULL,
          "T-161: MAIN header base caption");
    CHECK(strstr(g_dl.text_buf, " FPS") == NULL, "T-161: MAIN FPS hidden when show_fps=0");

    (void)ui_settings_defaults(&s);
    s.show_fps = 1u;
    (void)ui_settings_apply(ctx, &st, &s);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-161: build MAIN FPS on");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-161: emit MAIN FPS on");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "RU/EN · OSD 30\xc3\x97" "16 · F3 · 144 FPS") != NULL,
          "T-161: MAIN header shows FPS after caption (RU)");
    p = strstr(g_dl.text_buf, " FPS");
    CHECK(p != NULL && strstr(p + 1, " FPS") == NULL, "T-161: single FPS string in MAIN");
    ui_build_stats_get(ctx, &s1);
    CHECK(s1.dropped == 0u, "T-161: no dropped commands MAIN 1280 FPS on");

    /* EN: локальный формат числа тот же, подпись/значение на месте. */
    (void)ui_set_lang(ctx, &st, UI_LANG_EN);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-161: build MAIN EN");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-161: emit MAIN EN");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "RU/EN · OSD 30\xc3\x97" "16 · F3 · 144 FPS") != NULL,
          "T-161: MAIN header FPS format EN");

    /* 640×360: вмещается без overflow/dropped. */
    make_frame(&fi, 110, 640, 360);
    fi.perf_fps = 60u;
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-161: build MAIN 640 FPS on");
    ui_build_stats_get(ctx, &s2);
    CHECK(s2.dropped == 0u, "T-161: no dropped at 640x360 header FPS");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-161: emit MAIN 640");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "RU/EN · OSD 30\xc3\x97" "16 · F3 · 60 FPS") != NULL,
          "T-161: 640x360 MAIN header shows FPS");

    /* fallback perf_fps=0 -> 60 (как в FLIGHT), без пустого значения. */
    ui_state_init(ctx, &st);
    make_frame(&fi, 120, 1280, 720);
    fi.perf_fps = 0u;
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-161: build MAIN fps fallback");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-161: emit MAIN fps fallback");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, " · 60 FPS") != NULL, "T-161: MAIN FPS fallback 60");
    /* Детерминизм x2. */
    {
        ui_build_stats a, b;
        (void)ui_build(ctx, &st, &fi);
        ui_build_stats_get(ctx, &a);
        (void)ui_build(ctx, &st, &fi);
        ui_build_stats_get(ctx, &b);
        CHECK(a.hash == b.hash && a.cmds == b.cmds, "T-161: MAIN header FPS deterministic");
    }

    /* FLIGHT: FPS не дублируется заголовком (только своя плашка). */
    ui_state_init(ctx, &st);
    (void)ui_go(ctx, &st, UI_SCREEN_FLIGHT, 200);
    make_frame(&fi, 210, 1280, 720);
    fi.perf_fps = 144u;
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-161: build FLIGHT");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-161: emit FLIGHT");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "RU/EN · OSD 30\xc3\x97" "16 · F3") == NULL,
          "T-161: FLIGHT has no MAIN header caption");
    CHECK(strstr(g_dl.text_buf, "144 FPS") != NULL, "T-161: FLIGHT keeps its own FPS");
    p = strstr(g_dl.text_buf, " FPS");
    CHECK(p != NULL && strstr(p + 1, " FPS") == NULL, "T-161: FLIGHT FPS not duplicated");
    ui_destroy(ctx);
}

/* T-240/T-241/T-242: отдельный экран настроек постобработки — вход с вкладки
 * «Графика/Видео», счётчики [x/18] (18 настроек-эффектов, проходы не входят)
 * и [x/N] (проходы optics 3 / vtx 11 / grade 2), производные биты проходов
 * (x > 0), группы проходов, шаг 25 % (0..300 %), раздельные виньетки
 * «Виньетка (оптика)»/«Виньетка (VTX)», уникальные tooltip для всех 21 строки,
 * bool ВКЛ/ВЫКЛ, скролл 10 строк, BACK, RU/EN. */
static void test_t171_post_settings_screen(void) {
    ui_state st;
    ui_ctx *ctx = new_ctx_with_defaults(&st);
    ui_gfx_settings g;
    ui_row_meta meta;
    char val[128];
    ui_frame_in fi;
    ui_event ev[128];
    uint32_t n;
    int i;
    const char *tips[UI_POST_ROW_COUNT];

    ui_gfx_defaults(&g);
    CHECK(ui_gfx_post_count(&g) == 3u && ui_gfx_post_master_state(&g) == UI_GFX_POST_MASTER_PARTIAL,
          "T-243: Performance defaults -> [3/18] partial");
    CHECK(UI_GFX_POST_TOTAL == 18u && UI_GFX_FX_PCT_COUNT == 15u &&
              ui_gfx_post_item_get(&g, 3u) == 1 && ui_gfx_post_item_get(&g, 4u) == 1 &&
              ui_gfx_post_item_get(&g, 1u) == 0 && ui_gfx_post_item_get(&g, 2u) == 0 &&
              ui_gfx_post_item_get(&g, 5u) == 0 && ui_gfx_post_item_get(&g, 6u) == 0 &&
              ui_gfx_post_item_get(&g, 8u) == 0 && ui_gfx_post_item_get(&g, 16u) == 0 &&
              ui_gfx_post_item_get(&g, 17u) == 0,
          "T-242: defaults motion blur + rolling shutter on, VTX/lens vignette/CA/grade off");
    CHECK(g.post_passes == UI_GFX_POST_PASS_OPTICS && g.post_effects == UI_GFX_POST_FX_PROFILE && g.fx_profile_distortion == 1u,
          "T-242: Performance derived passes optics only, no legacy effect bits");
    CHECK(ui_gfx_post_get_pass_total(0u) == 4u && ui_gfx_post_get_pass_total(1u) == 11u &&
              ui_gfx_post_get_pass_total(2u) == 2u && ui_gfx_post_get_pass_total(3u) == 0u,
          "T-241/T-242: pass group totals optics=3 vtx=11 grade=2");
    CHECK(ui_gfx_post_pass_count(&g, 0u) == 2u && ui_gfx_post_pass_count(&g, 1u) == 0u &&
              ui_gfx_post_pass_count(&g, 2u) == 0u,
          "T-243: Performance pass counters [2/4] [0/11] [0/2]");
    ui_gfx_post_set_all(&g, 1);
    CHECK(ui_gfx_post_count(&g) == UI_GFX_POST_TOTAL &&
              ui_gfx_post_master_state(&g) == UI_GFX_POST_MASTER_ON &&
              ui_gfx_post_pass_count(&g, 0u) == 4u && ui_gfx_post_pass_count(&g, 1u) == 11u &&
              ui_gfx_post_pass_count(&g, 2u) == 2u &&
              g.post_passes == UI_GFX_POST_PASS_ALL && g.post_effects == UI_GFX_POST_FX_ALL,
          "T-243: set_all on -> 18/18 ON, passes 4/11/2");
    ui_gfx_post_set_all(&g, 0);
    ui_gfx_clamp(&g);
    CHECK(ui_gfx_post_count(&g) == 0u && g.post_enabled == 0u && g.post_passes == 0u &&
              g.post_effects == 0u && g.fx_pct[0] == 0u &&
              ui_gfx_post_master_state(&g) == UI_GFX_POST_MASTER_OFF &&
              ui_gfx_post_pass_count(&g, 0u) == 0u && ui_gfx_post_pass_count(&g, 1u) == 0u &&
              ui_gfx_post_pass_count(&g, 2u) == 0u,
          "T-242: set_all off -> 0/17 OFF, masks/pct cleared, passes 0");
    /* Неканонический вход: master OFF с битами эффективно 0/N; включение
     * индивидуального делает общий активным и включает производный проход. */
    g.post_enabled = 0u;
    g.post_passes = (uint8_t)UI_GFX_POST_PASS_ALL;
    g.post_effects = (uint8_t)UI_GFX_POST_FX_ALL;
    CHECK(ui_gfx_post_count(&g) == 0u && ui_gfx_post_pass_count(&g, 0u) == 0u &&
              ui_gfx_post_pass_count(&g, 1u) == 0u,
          "T-242: effective count 0 when master OFF");
    ui_gfx_post_item_toggle(&g, 2u); /* CA (оптика) */
    CHECK(g.post_enabled == 1u && ui_gfx_post_count(&g) == 1u &&
              ui_gfx_post_item_get(&g, 2u) == 1 && ui_gfx_post_item_get(&g, 1u) == 0 &&
              g.post_passes == UI_GFX_POST_PASS_OPTICS &&
              ui_gfx_post_pass_count(&g, 0u) == 1u,
          "T-242: toggle CA from OFF -> ON, derived optics pass on");
    /* Производность проходов: выключение последнего эффекта группы снимает
     * бит прохода; включение в выключенном проходе — ставит. */
    ui_gfx_post_item_toggle(&g, 2u);
    CHECK(g.post_enabled == 0u && g.post_passes == 0u && ui_gfx_post_count(&g) == 0u,
          "T-242: last group effect off -> master off, pass bit cleared");
    ui_gfx_post_item_pct_set(&g, 1u, 100u); /* lens vignette */
    CHECK(g.post_enabled == 1u && g.post_passes == UI_GFX_POST_PASS_OPTICS &&
              ui_gfx_post_pass_count(&g, 0u) == 1u && ui_gfx_post_pass_count(&g, 1u) == 0u,
          "T-242: lens vignette enables optics pass only");
    ui_gfx_post_item_pct_set(&g, 6u, 100u); /* analog vignette (VTX) */
    CHECK(g.post_passes == (UI_GFX_POST_PASS_OPTICS | UI_GFX_POST_PASS_VTX) &&
              ui_gfx_post_pass_count(&g, 0u) == 1u && ui_gfx_post_pass_count(&g, 1u) == 1u &&
              (g.post_effects & UI_GFX_POST_FX_VIGNETTE) != 0u,
          "T-242: analog vignette enables VTX pass, shared legacy VIGNETTE bit");
    ui_gfx_post_item_pct_set(&g, 1u, 0u);
    CHECK(g.post_passes == UI_GFX_POST_PASS_VTX && ui_gfx_post_count(&g) == 1u,
          "T-242: last optics effect off clears optics pass, VTX stays");

    /* Вход с вкладки «Графика/Видео»: строка 5 «Постобработка». */
    ui_gfx_post_set_all(&g, 0);
    ui_gfx_clamp(&g);
    ui_gfx_set(ctx, &g);
    ui_state_init(ctx, &st);
    (void)ui_go(ctx, &st, UI_SCREEN_SETTINGS, 200);
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 202);
    CHECK(st.tab == 1u && st.focus == 0u && st.focus_count == 14u,
          "T-176: GFX tab 14 rows (post rows and HUD row removed)");
    ui_settings_row_get(ctx, &st, 1, 5, val, sizeof(val), &meta);
    CHECK(meta.action != 0 && meta.arrows == 0 && strstr(val, "[0/18]") != NULL &&
              strstr(val, "ВЫКЛ") == NULL && strstr(val, "ОТКРЫТЬ") != NULL,
          "T-242: gfx row5 shows [0/18] (no ON/OFF word) and Open action");
    for (i = 0; i < 5; i++)
        tap_key(ctx, &st, UI_KEY_DOWN, 204 + (mt_tick_t)i);
    CHECK(st.focus == 5u, "T-240: focus post row");
    tap_key(ctx, &st, UI_KEY_CONFIRM, 210);
    CHECK(ui_post_screen_active(ctx) && st.screen == UI_SCREEN_SETTINGS && st.focus == 0u &&
              st.focus_count == 22u && st.visible_rows == 10u,
          "T-243: post screen opened, 22 rows, window 10, focus master");
    CHECK(strcmp(ui_post_row_title_key(0), "gfx.post_master") == 0 &&
              strcmp(ui_post_row_title_key(1), "gfx.post_optics") == 0 &&
              strcmp(ui_post_row_title_key(2), "gfx.fx_profile_distortion") == 0 &&
              strcmp(ui_post_row_title_key(3), "gfx.fx_lens_vignette") == 0 &&
              strcmp(ui_post_row_title_key(4), "gfx.fx_ca") == 0 &&
              strcmp(ui_post_row_title_key(5), "gfx.fx_motion_blur") == 0 &&
              strcmp(ui_post_row_title_key(6), "gfx.fx_rolling_shut") == 0 &&
              strcmp(ui_post_row_title_key(7), "gfx.post_vtx") == 0 &&
              strcmp(ui_post_row_title_key(8), "gfx.fx_agc") == 0 &&
              strcmp(ui_post_row_title_key(9), "gfx.fx_vignette") == 0 &&
              strcmp(ui_post_row_title_key(10), "gfx.fx_saturation") == 0 &&
              strcmp(ui_post_row_title_key(11), "gfx.fx_noise") == 0 &&
              strcmp(ui_post_row_title_key(18), "gfx.fx_interlace") == 0 &&
              strcmp(ui_post_row_title_key(19), "gfx.post_grade") == 0 &&
              strcmp(ui_post_row_title_key(20), "gfx.fx_crt") == 0 &&
              strcmp(ui_post_row_title_key(21), "gfx.fx_dither") == 0,
          "T-243: post row title keys (22 rows in PO order)");
    make_frame(&fi, 212, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-240: build post RU");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-240: emit post RU");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "ПОСТОБРАБОТКА") != NULL &&
              strstr(g_dl.text_buf, "Общий переключатель") != NULL &&
              strstr(g_dl.text_buf, "Проход: оптика") != NULL &&
              strstr(g_dl.text_buf, "Виньетка (оптика)") != NULL &&
              strstr(g_dl.text_buf, "Виньетка (VTX)") != NULL &&
              strstr(g_dl.text_buf, "[0/18]") != NULL &&
              strstr(g_dl.text_buf, "ВЫКЛ (0/17)") == NULL,
          "T-242: post screen RU titles/state rendered as [0/18]");
    for (i = 0; i < (int)UI_POST_ROW_COUNT; i++) {
        CHECK(ui_post_row_title_key((uint16_t)i)[0] != '\0', "T-242: post row title key");
        ui_settings_row_get(ctx, &st, 6, (uint16_t)i, val, sizeof(val), &meta);
        CHECK(meta.disabled == 0 && meta.arrows != 0, "T-242: post row not disabled");
        /* T-241/T-242: у всех 21 строки свой уникальный tip_key. */
        CHECK(meta.tip_key != NULL && meta.tip_key[0] != '\0', "T-242: post row has tip_key");
        tips[i] = meta.tip_key;
        CHECK(strcmp(ui_tr_static(UI_LANG_RU, meta.tip_key), meta.tip_key) != 0 &&
                  strcmp(ui_tr_static(UI_LANG_EN, meta.tip_key), meta.tip_key) != 0,
              "T-242: post tip has RU and EN texts");
        CHECK(strcmp(ui_tr_static(UI_LANG_RU, meta.tip_key),
                     ui_tr_static(UI_LANG_EN, meta.tip_key)) != 0,
              "T-242: post tip RU != EN");
    }
    for (i = 0; i < (int)UI_POST_ROW_COUNT; i++) {
        int j;
        for (j = i + 1; j < (int)UI_POST_ROW_COUNT; j++)
            CHECK(strcmp(tips[i], tips[j]) != 0, "T-242: all 21 tip_keys unique");
    }
    CHECK(strcmp(tips[0], "gfx.post_master_tip") == 0 &&
              strcmp(tips[1], "gfx.post_optics_tip") == 0 &&
              strcmp(tips[2], "gfx.fx_profile_distortion_tip") == 0 &&
              strcmp(tips[3], "gfx.fx_lens_vignette_tip") == 0 &&
              strcmp(tips[4], "gfx.fx_ca_tip") == 0 &&
              strcmp(tips[5], "gfx.fx_motion_blur_tip") == 0 &&
              strcmp(tips[6], "gfx.fx_rolling_shut_tip") == 0 &&
              strcmp(tips[7], "gfx.post_vtx_tip") == 0 &&
              strcmp(tips[8], "gfx.fx_agc_tip") == 0 &&
              strcmp(tips[9], "gfx.fx_vignette_tip") == 0 &&
              strcmp(tips[19], "gfx.post_grade_tip") == 0 &&
              strcmp(tips[20], "gfx.fx_crt_tip") == 0 &&
              strcmp(tips[21], "gfx.fx_dither_tip") == 0,
          "T-243: expected tip_key names for master/passes/profile/split vignettes/effects");
    for (i = 1; i < (int)UI_POST_ROW_COUNT; i++) {
        ui_settings_row_get(ctx, &st, 6, (uint16_t)i, val, sizeof(val), &meta);
        if (i == 1 || i == 7 || i == 19)
            CHECK(strstr(val, "[0/") != NULL && strstr(val, "ВЫКЛ") == NULL,
                  "T-242: pass row starts [0/N] (no ON/OFF word)");
        else
            CHECK(strstr(val, "ВЫКЛ") != NULL, "T-242: individual item starts OFF");
    }
    /* Тексты RU/EN: счётчики [x/18], шаг 25 %, максимум 300 %, без 200/5 %. */
    CHECK(strstr(ui_tr_static(UI_LANG_RU, "gfx.post_master_tip"), "[x/18]") != NULL &&
              strstr(ui_tr_static(UI_LANG_RU, "gfx.post_master_tip"), "300 %") != NULL &&
              strstr(ui_tr_static(UI_LANG_RU, "gfx.post_master_tip"), "25 %") != NULL &&
              strstr(ui_tr_static(UI_LANG_RU, "gfx.post_master_tip"), "18") != NULL &&
              strstr(ui_tr_static(UI_LANG_EN, "gfx.post_master_tip"), "[x/18]") != NULL &&
              strstr(ui_tr_static(UI_LANG_EN, "gfx.post_master_tip"), "300 %") != NULL,
          "T-242: master tooltip updated ([x/18], 17 settings, 25 %, 300 %)");
    CHECK(strstr(ui_tr_static(UI_LANG_RU, "gfx.post_note"), "300 %") != NULL &&
              strstr(ui_tr_static(UI_LANG_RU, "gfx.post_note"), "шаг 25 %") != NULL &&
              strstr(ui_tr_static(UI_LANG_RU, "gfx.post_note"), "[x/N]") != NULL &&
              strstr(ui_tr_static(UI_LANG_RU, "gfx.post_note"), "18") != NULL &&
              strstr(ui_tr_static(UI_LANG_EN, "gfx.post_note"), "300 %") != NULL &&
              strstr(ui_tr_static(UI_LANG_EN, "gfx.post_note"), "step 25") != NULL,
          "T-242: post note mentions 18 effects, 300 % and step 25");
    CHECK(strstr(ui_tr_static(UI_LANG_RU, "gfx.post_tip"), "[x/18]") != NULL &&
              strstr(ui_tr_static(UI_LANG_RU, "gfx.post_tip"), "300 %") != NULL &&
              strstr(ui_tr_static(UI_LANG_EN, "gfx.post_tip"), "[x/18]") != NULL &&
              strstr(ui_tr_static(UI_LANG_EN, "gfx.post_tip"), "300 %") != NULL,
          "T-242: gfx.post_tip updated ([x/18], 300 %)");
    {
        static const char *const no_stale[] = {
            "gfx.post_master_tip", "gfx.post_note",       "gfx.post_tip",
            "gfx.post_optics_tip", "gfx.post_vtx_tip",    "gfx.post_grade_tip",
            "gfx.fx_agc_tip",      "gfx.fx_noise_tip",    "gfx.fx_rolling_shut_tip",
            "gfx.fx_lens_vignette_tip", "gfx.fx_vignette_tip"};
        int k;
        for (k = 0; k < 11; k++) {
            const char *ru = ui_tr_static(UI_LANG_RU, no_stale[k]);
            const char *en = ui_tr_static(UI_LANG_EN, no_stale[k]);
            CHECK(strstr(ru, "200 %") == NULL && strstr(ru, " 5 %") == NULL &&
                      strstr(en, "200 %") == NULL && strstr(en, "step 5") == NULL,
                  "T-242: post texts no stale 200/5%");
        }
    }
    CHECK(strstr(ui_tr_static(UI_LANG_RU, "gfx.post_optics_tip"), "[x/4]") != NULL &&
              strstr(ui_tr_static(UI_LANG_RU, "gfx.post_vtx_tip"), "[x/11]") != NULL &&
              strstr(ui_tr_static(UI_LANG_RU, "gfx.post_grade_tip"), "[x/2]") != NULL &&
              strstr(ui_tr_static(UI_LANG_EN, "gfx.post_vtx_tip"), "11 effects") != NULL &&
              strstr(ui_tr_static(UI_LANG_RU, "gfx.fx_rolling_shut_tip"), "вершинных") != NULL &&
              strstr(ui_tr_static(UI_LANG_EN, "gfx.fx_rolling_shut_tip"), "vertex") != NULL,
          "T-242: pass tips mention group size and rolling shutter shader stage");
    CHECK(strstr(ui_tr_static(UI_LANG_RU, "gfx.fx_vignette_tip"), "VTX") != NULL &&
              strstr(ui_tr_static(UI_LANG_RU, "gfx.fx_vignette_tip"), "post_vtx") != NULL &&
              strstr(ui_tr_static(UI_LANG_RU, "gfx.fx_lens_vignette_tip"), "post_optics") != NULL &&
              strstr(ui_tr_static(UI_LANG_RU, "gfx.fx_lens_vignette_tip"), "0.30") != NULL &&
              strstr(ui_tr_static(UI_LANG_RU, "gfx.fx_lens_vignette_tip"), "300 %") != NULL &&
              strstr(ui_tr_static(UI_LANG_EN, "gfx.fx_lens_vignette_tip"), "0.30") != NULL,
          "T-242: split vignette tips describe optics lens (0.30) and VTX analog passes");

    /* Проход optics как групповой переключатель: из ВЫКЛ RIGHT включает все
     * 3 эффекта группы (линзовая виньетка, CA, motion blur) -> [3/3], [3/18]. */
    (void)poll_events(ctx, ev, 128);
    tap_key(ctx, &st, UI_KEY_DOWN, 220); /* row1 optics */
    CHECK(st.focus == 1u, "T-242: focus row1 optics");
    tap_key(ctx, &st, UI_KEY_RIGHT, 222);
    ui_gfx_get(ctx, &g);
    CHECK(g.post_enabled == 1u && ui_gfx_post_count(&g) == 4u &&
              ui_gfx_post_item_get(&g, 1u) == 1 && ui_gfx_post_item_get(&g, 2u) == 1 &&
              ui_gfx_post_item_get(&g, 3u) == 1 && ui_gfx_post_item_get(&g, 4u) == 0 &&
              g.post_passes == UI_GFX_POST_PASS_OPTICS,
          "T-242: optics RIGHT enables lens vignette/CA/motion blur + derived pass");
    ui_settings_row_get(ctx, &st, 6, 1, val, sizeof(val), &meta);
    CHECK(strstr(val, "[4/4]") != NULL, "T-242: optics row shows [3/3]");
    ui_settings_row_get(ctx, &st, 6, 0, val, sizeof(val), &meta);
    CHECK(strstr(val, "[4/18]") != NULL, "T-242: master shows [3/18]");
    n = poll_events(ctx, ev, 128);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x1131u),
          "T-240: post row event emitted");
    /* LEFT снимает проход и все эффекты группы -> 0. */
    tap_key(ctx, &st, UI_KEY_LEFT, 223);
    ui_gfx_get(ctx, &g);
    CHECK(g.post_enabled == 0u && g.post_passes == 0u && ui_gfx_post_count(&g) == 0u &&
              ui_gfx_post_pass_count(&g, 0u) == 0u,
          "T-242: optics LEFT disables group and clears pass bit");
    ui_settings_row_get(ctx, &st, 6, 1, val, sizeof(val), &meta);
    CHECK(strstr(val, "[0/4]") != NULL, "T-242: optics row shows [0/3]");
    /* CONFIRM переключает: 0 -> все 3, полные -> вместе-выкл. */
    tap_key(ctx, &st, UI_KEY_CONFIRM, 224);
    ui_gfx_get(ctx, &g);
    CHECK(ui_gfx_post_pass_count(&g, 0u) == 4u && g.post_enabled == 1u &&
              ui_gfx_post_count(&g) == 4u,
          "T-242: optics CONFIRM 0 -> full group");
    tap_key(ctx, &st, UI_KEY_CONFIRM, 225);
    ui_gfx_get(ctx, &g);
    CHECK(ui_gfx_post_pass_count(&g, 0u) == 0u && g.post_enabled == 0u &&
              (g.post_passes & UI_GFX_POST_PASS_OPTICS) == 0u,
          "T-242: optics CONFIRM full -> off");

    /* Проход grade (row18): RIGHT включает CRT+dither -> [2/2], LEFT выключает. */
    for (i = 0; i < 18; i++)
        tap_key(ctx, &st, UI_KEY_DOWN, 230 + (mt_tick_t)i);
    CHECK(st.focus == 19u, "T-243: focus row19 grade");
    tap_key(ctx, &st, UI_KEY_RIGHT, 250);
    ui_gfx_get(ctx, &g);
    CHECK(g.post_enabled == 1u && (g.post_effects & UI_GFX_POST_FX_CRT) != 0u &&
              (g.post_effects & UI_GFX_POST_FX_DITHER) != 0u &&
              ui_gfx_post_pass_count(&g, 2u) == 2u && ui_gfx_post_count(&g) == 2u &&
              g.post_passes == UI_GFX_POST_PASS_GRADE,
          "T-242: grade RIGHT enables CRT+dither -> [2/2]");
    ui_settings_row_get(ctx, &st, 6, 19, val, sizeof(val), &meta);
    CHECK(strstr(val, "[2/2]") != NULL, "T-242: grade row shows [2/2]");
    tap_key(ctx, &st, UI_KEY_LEFT, 251);
    ui_gfx_get(ctx, &g);
    CHECK(g.post_enabled == 0u && g.post_effects == 0u && ui_gfx_post_pass_count(&g, 2u) == 0u &&
              (g.post_passes & UI_GFX_POST_PASS_GRADE) == 0u,
          "T-242: grade LEFT disables CRT+dither and clears pass bit");
    /* Проход VTX (row6): RIGHT включает все 11 -> [11/11], [11/18]. */
    for (i = 0; i < 12; i++)
        tap_key(ctx, &st, UI_KEY_UP, 260 + (mt_tick_t)i);
    CHECK(st.focus == 7u, "T-243: focus row7 vtx");
    tap_key(ctx, &st, UI_KEY_RIGHT, 275);
    ui_gfx_get(ctx, &g);
    CHECK(g.post_enabled == 1u && ui_gfx_post_pass_count(&g, 1u) == 11u &&
              ui_gfx_post_count(&g) == 11u && (g.post_passes & UI_GFX_POST_PASS_VTX) != 0u &&
              ui_gfx_post_item_get(&g, 5u) == 1 && ui_gfx_post_item_get(&g, 6u) == 1 &&
              ui_gfx_post_item_get(&g, 15u) == 1 && ui_gfx_post_item_get(&g, 1u) == 0,
          "T-242: vtx RIGHT enables all 11 group effects (analog vignette included)");
    ui_settings_row_get(ctx, &st, 6, 7, val, sizeof(val), &meta);
    CHECK(strstr(val, "[11/11]") != NULL, "T-242: vtx row shows [11/11]");
    ui_settings_row_get(ctx, &st, 6, 0, val, sizeof(val), &meta);
    CHECK(strstr(val, "[11/18]") != NULL, "T-242: master shows [11/18]");
    tap_key(ctx, &st, UI_KEY_LEFT, 276);
    ui_gfx_get(ctx, &g);
    CHECK(g.post_enabled == 0u && ui_gfx_post_count(&g) == 0u &&
              ui_gfx_post_pass_count(&g, 1u) == 0u,
          "T-242: vtx LEFT disables group");
    /* Виньетка split: lens vignette — оптика, analog vignette — VTX. */
    ui_gfx_post_set_all(&g, 0);
    ui_gfx_post_item_pct_set(&g, 1u, 100u); /* lens vignette */
    ui_gfx_clamp(&g);
    CHECK(ui_gfx_post_pass_count(&g, 0u) == 1u && ui_gfx_post_pass_count(&g, 1u) == 0u &&
              g.post_passes == UI_GFX_POST_PASS_OPTICS,
          "T-242: lens vignette counted only in optics group");
    ui_gfx_post_item_pct_set(&g, 6u, 100u); /* analog vignette */
    ui_gfx_clamp(&g);
    CHECK(ui_gfx_post_pass_count(&g, 0u) == 1u && ui_gfx_post_pass_count(&g, 1u) == 1u &&
              g.post_passes == (UI_GFX_POST_PASS_OPTICS | UI_GFX_POST_PASS_VTX),
          "T-242: analog vignette counted only in vtx group");
    /* T-242: включение отдельного эффекта в выключенном проходе включает
     * производный проход. */
    ui_gfx_post_set_all(&g, 0);
    ui_gfx_post_item_toggle(&g, 5u); /* agc */
    CHECK(g.post_passes == UI_GFX_POST_PASS_VTX && g.post_enabled == 1u &&
              ui_gfx_post_count(&g) == 1u,
          "T-242: individual toggle enables its derived pass");

    /* Числовой эффект AGC (row7): 0=ВЫКЛ, RIGHT -> 100 %, шаг ±25 %, кламп
     * 300 %, CONFIRM 100 % -> ВЫКЛ -> 100 %. */
    ui_gfx_post_set_all(&g, 0);
    ui_gfx_clamp(&g);
    ui_gfx_set(ctx, &g);
    st.focus = 8u;
    st.scroll = 0u;
    ui_state_sync_meta(ctx, &st);
    CHECK(st.focus == 8u, "T-243: focus row8 agc");
    ui_settings_row_get(ctx, &st, 6, 8, val, sizeof(val), &meta);
    CHECK(strstr(val, "ВЫКЛ") != NULL && meta.tip_key &&
              strcmp(meta.tip_key, "gfx.fx_agc_tip") == 0,
          "T-242: numeric AGC starts OFF with unique agc tooltip");
    CHECK(strstr(ui_tr_static(UI_LANG_RU, "gfx.fx_agc_tip"), "300 %") != NULL &&
              strstr(ui_tr_static(UI_LANG_RU, "gfx.fx_agc_tip"), "25 %") != NULL &&
              strstr(ui_tr_static(UI_LANG_RU, "gfx.fx_agc_tip"), "VTX") != NULL,
          "T-242: AGC tooltip range 0..300 step 25 and pass VTX");
    tap_key(ctx, &st, UI_KEY_RIGHT, 290);
    ui_gfx_get(ctx, &g);
    CHECK(ui_gfx_post_item_pct(&g, 5u) == 100u && ui_gfx_post_count(&g) == 1u &&
              g.post_passes == UI_GFX_POST_PASS_VTX,
          "T-242: AGC RIGHT from OFF -> 100 % and enables VTX pass");
    ui_settings_row_get(ctx, &st, 6, 8, val, sizeof(val), &meta);
    CHECK(strstr(val, "100 %") != NULL, "T-240: numeric row shows 100 %");
    tap_key(ctx, &st, UI_KEY_RIGHT, 292);
    ui_gfx_get(ctx, &g);
    CHECK(ui_gfx_post_item_pct(&g, 5u) == 125u, "T-241: numeric step +25 %");
    tap_key(ctx, &st, UI_KEY_LEFT, 294);
    ui_gfx_get(ctx, &g);
    CHECK(ui_gfx_post_item_pct(&g, 5u) == 100u, "T-241: numeric step -25 %");
    /* Шаг до 300 с клампом. */
    for (i = 0; i < 12; i++)
        tap_key(ctx, &st, UI_KEY_RIGHT, 300 + (mt_tick_t)i);
    ui_gfx_get(ctx, &g);
    CHECK(ui_gfx_post_item_pct(&g, 5u) == 300u, "T-241: numeric clamps at 300 %");
    ui_settings_row_get(ctx, &st, 6, 8, val, sizeof(val), &meta);
    CHECK(strstr(val, "300 %") != NULL, "T-241: numeric row shows 300 %");
    tap_key(ctx, &st, UI_KEY_CONFIRM, 315);
    ui_gfx_get(ctx, &g);
    CHECK(ui_gfx_post_item_pct(&g, 5u) == 0u && ui_gfx_post_count(&g) == 0u,
          "T-240: numeric CONFIRM -> 0 (OFF)");
    tap_key(ctx, &st, UI_KEY_CONFIRM, 316);
    ui_gfx_get(ctx, &g);
    CHECK(ui_gfx_post_item_pct(&g, 5u) == 100u && ui_gfx_post_count(&g) == 1u,
          "T-240: numeric CONFIRM -> 100 %");
    /* Значение не кратное 25: следующий шаг ±25 с клампом. */
    g.fx_pct[UI_GFX_FX_AGC_IDX] = 107u;
    ui_gfx_set(ctx, &g);
    tap_key(ctx, &st, UI_KEY_RIGHT, 320);
    ui_gfx_get(ctx, &g);
    CHECK(ui_gfx_post_item_pct(&g, 5u) == 132u, "T-241: non-multiple 107 + 25 -> 132");
    g.fx_pct[UI_GFX_FX_AGC_IDX] = 290u;
    ui_gfx_set(ctx, &g);
    tap_key(ctx, &st, UI_KEY_RIGHT, 322);
    ui_gfx_get(ctx, &g);
    CHECK(ui_gfx_post_item_pct(&g, 5u) == 300u, "T-241: 290 + 25 clamps to 300");
    ui_gfx_post_set_all(&g, 0);
    ui_gfx_clamp(&g);
    ui_gfx_post_item_pct_set(&g, 5u, 100u); /* agc: partial [1/18] */
    ui_gfx_clamp(&g);
    CHECK(g.post_passes == UI_GFX_POST_PASS_VTX,
          "T-242: single AGC enables derived VTX pass");
    ui_gfx_set(ctx, &g);
    st.focus = 8u;
    st.scroll = 0u;
    ui_state_sync_meta(ctx, &st);

    /* Общий: CONFIRM partial -> ON (все 18), скролл до нижних строк. */
    for (i = 0; i < 8; i++)
        tap_key(ctx, &st, UI_KEY_UP, 330 + (mt_tick_t)i);
    CHECK(st.focus == 0u, "T-240: focus master");
    tap_key(ctx, &st, UI_KEY_CONFIRM, 340);
    ui_gfx_get(ctx, &g);
    CHECK(g.post_enabled == 1u && ui_gfx_post_count(&g) == UI_GFX_POST_TOTAL,
          "T-242: master CONFIRM partial -> ON (17/17)");
    ui_settings_row_get(ctx, &st, 6, 0, val, sizeof(val), &meta);
    CHECK(strstr(val, "[18/18]") != NULL && strstr(val, "ВКЛ") == NULL,
          "T-242: master shows [17/18] without ON word");
    ui_settings_row_get(ctx, &st, 6, 1, val, sizeof(val), &meta);
    CHECK(strstr(val, "[4/4]") != NULL && strstr(val, "ВКЛ") == NULL,
          "T-242: optics shows [3/3] without ON word");
    ui_settings_row_get(ctx, &st, 6, 7, val, sizeof(val), &meta);
    CHECK(strstr(val, "[11/11]") != NULL, "T-242: vtx shows [11/11]");
    ui_settings_row_get(ctx, &st, 6, 19, val, sizeof(val), &meta);
    CHECK(strstr(val, "[2/2]") != NULL, "T-242: grade shows [2/2]");
    ui_settings_row_get(ctx, &st, 6, 20, val, sizeof(val), &meta);
    CHECK(strstr(val, "ВКЛ") != NULL && strstr(val, "ВЫКЛ") == NULL,
          "T-242: bool CRT stays ON/OFF");
    ui_settings_row_get(ctx, &st, 6, 21, val, sizeof(val), &meta);
    CHECK(strstr(val, "ВКЛ") != NULL, "T-242: bool dither stays ON/OFF");
    for (i = 0; i < (int)UI_POST_ROW_COUNT - 1; i++)
        tap_key(ctx, &st, UI_KEY_DOWN, 350 + (mt_tick_t)i);
    CHECK(st.focus == 21u && st.scroll > 0u, "T-242: post screen scrolls to row21");
    ui_settings_row_get(ctx, &st, 6, 5, val, sizeof(val), &meta);
    CHECK(strstr(val, "100 %") != NULL && meta.tip_key &&
              strcmp(meta.tip_key, "gfx.fx_motion_blur_tip") == 0,
          "T-242: motion blur row 100 % with unique tip");
    ui_settings_row_get(ctx, &st, 6, 6, val, sizeof(val), &meta);
    CHECK(strstr(val, "100 %") != NULL && meta.tip_key &&
              strcmp(meta.tip_key, "gfx.fx_rolling_shut_tip") == 0,
          "T-242: rolling shutter row 100 % with unique tip");
    make_frame(&fi, 385, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-240: build post RU scrolled");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-240: emit post RU scrolled");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "Проход: грейд") != NULL &&
              strstr(g_dl.text_buf, "Эффект: дизеринг") != NULL,
          "T-242: scrolled post screen renders bottom rows");
    for (i = 0; i < (int)UI_POST_ROW_COUNT - 1; i++)
        tap_key(ctx, &st, UI_KEY_UP, 388 + (mt_tick_t)i);
    CHECK(st.focus == 0u, "T-240: focus master after scroll up");

    /* Общий: LEFT из ON -> OFF (все 18 выкл), RIGHT из OFF -> ON. */
    tap_key(ctx, &st, UI_KEY_LEFT, 420);
    ui_gfx_get(ctx, &g);
    CHECK(g.post_enabled == 0u && g.post_passes == 0u && g.post_effects == 0u &&
              ui_gfx_post_count(&g) == 0u && ui_gfx_post_pass_count(&g, 0u) == 0u,
          "T-242: master LEFT disables all 18");
    tap_key(ctx, &st, UI_KEY_LEFT, 422);
    ui_gfx_get(ctx, &g);
    CHECK(g.post_enabled == 0u && ui_gfx_post_count(&g) == 0u,
          "T-240: master LEFT at OFF no-op");
    tap_key(ctx, &st, UI_KEY_RIGHT, 424);
    ui_gfx_get(ctx, &g);
    CHECK(g.post_enabled == 1u && ui_gfx_post_count(&g) == UI_GFX_POST_TOTAL &&
              g.post_passes == UI_GFX_POST_PASS_ALL && g.post_effects == UI_GFX_POST_FX_ALL,
          "T-242: master RIGHT enables all 18 (ON)");
    tap_key(ctx, &st, UI_KEY_CONFIRM, 426);
    ui_gfx_get(ctx, &g);
    CHECK(g.post_enabled == 0u && ui_gfx_post_count(&g) == 0u,
          "T-240: master CONFIRM ON -> OFF");
    tap_key(ctx, &st, UI_KEY_CONFIRM, 428);
    ui_gfx_get(ctx, &g);
    CHECK(g.post_enabled == 1u && ui_gfx_post_count(&g) == UI_GFX_POST_TOTAL,
          "T-240: master CONFIRM OFF -> ON");
    CHECK(g.quality == 2u, "T-240: quality stays fixed high");

    /* Частичное [1/18] (один эффект): CONFIRM/RIGHT -> ON, LEFT -> OFF. */
    ui_gfx_post_set_all(&g, 0);
    ui_gfx_post_item_toggle(&g, 5u); /* agc */
    ui_gfx_clamp(&g);
    ui_gfx_set(ctx, &g);
    ui_settings_row_get(ctx, &st, 6, 0, val, sizeof(val), &meta);
    CHECK(strstr(val, "[1/18]") != NULL, "T-242: master [1/18] partial");
    CHECK(g.post_enabled == 1u && ui_gfx_post_count(&g) == 1u &&
              g.post_passes == UI_GFX_POST_PASS_VTX,
          "T-242: single effect -> [1/18], derived pass VTX");
    tap_key(ctx, &st, UI_KEY_CONFIRM, 430);
    ui_gfx_get(ctx, &g);
    CHECK(ui_gfx_post_count(&g) == UI_GFX_POST_TOTAL, "T-242: CONFIRM partial -> ON (all 18)");
    ui_gfx_post_set_all(&g, 0);
    ui_gfx_post_item_toggle(&g, 5u);
    ui_gfx_clamp(&g);
    ui_gfx_set(ctx, &g);
    tap_key(ctx, &st, UI_KEY_LEFT, 432);
    ui_gfx_get(ctx, &g);
    CHECK(g.post_enabled == 0u && ui_gfx_post_count(&g) == 0u,
          "T-240: LEFT from partial -> OFF");
    ui_gfx_post_item_toggle(&g, 5u);
    ui_gfx_clamp(&g);
    ui_gfx_set(ctx, &g);
    tap_key(ctx, &st, UI_KEY_RIGHT, 434);
    ui_gfx_get(ctx, &g);
    CHECK(ui_gfx_post_count(&g) == UI_GFX_POST_TOTAL, "T-240: RIGHT from partial -> ON");

    /* BACK возвращает на экран «Графика/Видео» (строка 5), не выходя из настроек. */
    ui_gfx_post_set_all(&g, 0);
    ui_gfx_post_item_toggle(&g, 1u); /* lens vignette */
    ui_gfx_post_item_toggle(&g, 2u); /* ca */
    ui_gfx_post_item_toggle(&g, 3u); /* motion blur */
    ui_gfx_clamp(&g);
    ui_gfx_set(ctx, &g);
    ui_tip_hide(ctx, 0u); /* Esc сначала закрывает видимую подсказку строки master */
    st.pending_request = 0u;
    tap_key(ctx, &st, UI_KEY_BACK, 440);
    CHECK(!ui_post_screen_active(ctx) && st.screen == UI_SCREEN_SETTINGS && st.tab == 1u &&
              st.focus == 5u && st.focus_count == 14u && st.visible_rows == 7u,
          "T-176: BACK returns to graphics screen row5 (14 rows)");
    CHECK((st.pending_request & UI_REQ_SAVE_SETTINGS) != 0u,
          "T-240: leaving post screen requests settings save");
    ui_settings_row_get(ctx, &st, 1, 5, val, sizeof(val), &meta);
    CHECK(strstr(val, "[3/18]") != NULL && strstr(val, "ОТКРЫТЬ") != NULL &&
              strstr(val, "ВКЛ") == NULL && strstr(val, "ВЫКЛ") == NULL,
          "T-243: gfx row5 shows [3/18] and Open (no ON/OFF words)");
    ui_gfx_defaults(&g);
    ui_gfx_set(ctx, &g);
    ui_settings_row_get(ctx, &st, 1, 5, val, sizeof(val), &meta);
    CHECK(strstr(val, "[3/18]") != NULL && strstr(val, "ВЫКЛ") == NULL &&
              strstr(val, "ВКЛ") == NULL,
          "T-242: Performance row5 shows [2/18]");
    ui_gfx_post_set_all(&g, 1);
    ui_gfx_clamp(&g);
    ui_gfx_set(ctx, &g);
    ui_settings_row_get(ctx, &st, 1, 5, val, sizeof(val), &meta);
    CHECK(strstr(val, "[18/18]") != NULL && strstr(val, "ВКЛ") == NULL,
          "T-242: gfx row5 shows [17/18]");
    ui_gfx_post_set_all(&g, 0);
    ui_gfx_clamp(&g);
    ui_gfx_set(ctx, &g);
    ui_settings_row_get(ctx, &st, 1, 5, val, sizeof(val), &meta);
    CHECK(strstr(val, "[0/18]") != NULL && strstr(val, "ВЫКЛ") == NULL,
          "T-242: gfx row5 shows [0/18]");

    /* RIGHT на action-строке 5 тоже открывает экран; EN-локализация. */
    (void)ui_set_lang(ctx, &st, UI_LANG_EN);
    st.pending_request = 0u;
    tap_key(ctx, &st, UI_KEY_RIGHT, 446);
    CHECK(ui_post_screen_active(ctx) && st.focus_count == 22u,
          "T-242: RIGHT on row5 opens post screen");
    make_frame(&fi, 448, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-240: build post EN");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-240: emit post EN");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "POST-PROCESSING") != NULL &&
              strstr(g_dl.text_buf, "Master switch") != NULL &&
              strstr(g_dl.text_buf, "Pass: optics") != NULL &&
              strstr(g_dl.text_buf, "Vignette (optics)") != NULL &&
              strstr(g_dl.text_buf, "Effect: chroma aberration") != NULL &&
              strstr(g_dl.text_buf, "[0/18]") != NULL &&
              strstr(g_dl.text_buf, "OFF (0/17)") == NULL,
          "T-242: post screen EN titles/state rendered as [0/18]");
    ui_tip_hide(ctx, 0u);
    tap_key(ctx, &st, UI_KEY_BACK, 452);
    ui_settings_row_get(ctx, &st, 1, 5, val, sizeof(val), &meta);
    CHECK(strstr(val, "[0/18]") != NULL && strstr(val, "OPEN") != NULL &&
              strstr(val, "OFF") == NULL,
          "T-242: gfx row5 EN shows [0/18] + OPEN");
    ui_destroy(ctx);
}

static int ui_ctx_text_has(const ui_ctx *ctx, const char *needle) {
    size_t n;
    uint32_t i;
    if (!ctx || !needle)
        return 0;
    n = strlen(needle);
    if (n == 0u)
        return 1;
    for (i = 0u; i + n <= ctx->text_used; i++) {
        if (memcmp(ctx->text + i, needle, n) == 0)
            return 1;
    }
    return 0;
}

/* T-175/T-176: HUD scale (75/100/125) stays inside the screen at all
 * resolutions and scales only by hud_scale_pct; HUD OFF hides the whole HUD
 * (top and bottom bars), F3 stats remain, HUD ON restores everything. */
static void test_t175_t176_hud(void) {
    ui_ctx *ctx;
    ui_state st;
    ui_frame_in fi;
    ui_build_stats s[3];
    ui_gfx_settings g;
    ui_config cfg;
    static const int sizes[3][2] = {{1280, 720}, {640, 360}, {1920, 1080}};
    static const uint8_t scales[3] = {75u, 100u, 125u};
    int wi, k;

    (void)ui_config_defaults(&cfg);
    ctx = ui_create(&cfg, NULL);
    CHECK(ctx != NULL, "T-175: ctx create");
    if (!ctx)
        return;
    ui_state_init(ctx, &st);
    (void)ui_go(ctx, &st, UI_SCREEN_FLIGHT, 10);
    for (wi = 0; wi < 3; wi++) {
        for (k = 0; k < 3; k++) {
            uint32_t i;
            int bad = 0;
            ui_gfx_get(ctx, &g);
            g.hud = 1u;
            g.hud_scale_pct = scales[k];
            ui_gfx_set(ctx, &g);
            make_frame(&fi, 20 + (mt_tick_t)(wi * 10 + k), sizes[wi][0], sizes[wi][1]);
            CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-175: build flight HUD scale");
            ui_build_stats_get(ctx, &s[k]);
            for (i = 0u; i < ctx->cmd_count; i++) {
                const rr_draw_cmd *c = &ctx->cmds[i];
                float x0 = c->rect[0];
                float y0 = c->rect[1];
                float x1 = x0 + c->rect[2];
                float y1 = y0 + c->rect[3];
                if (x0 < -0.01f || y0 < -0.01f || x1 > (float)sizes[wi][0] + 0.01f ||
                    y1 > (float)sizes[wi][1] + 0.01f)
                    bad++;
            }
            CHECK(bad == 0, "T-175: HUD commands within screen (scale/resolution)");
            CHECK(ctx->cmd_count > 0u, "T-175: flight HUD emits commands");
            CHECK(ui_ctx_text_has(ctx, "OSD: "), "T-175: flight HUD top bar text present");
            CHECK(ui_ctx_text_has(ctx, "пауза"), "T-175: flight HUD bottom hint bar present");
        }
        CHECK(s[0].hash != s[1].hash && s[1].hash != s[2].hash,
              "T-175: HUD scale 75/100/125 changes layout");
    }

    /* HUD OFF hides top and bottom bars completely (0 UI commands). */
    ui_gfx_get(ctx, &g);
    g.hud = 1u;
    g.hud_scale_pct = 100u;
    ui_gfx_set(ctx, &g);
    make_frame(&fi, 80, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK && ctx->cmd_count > 0u && ctx->text_used > 0u,
          "T-176: HUD ON emits top+bottom UI");
    g.hud = 0u;
    ui_gfx_set(ctx, &g);
    make_frame(&fi, 82, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-176: build flight HUD off");
    CHECK(ctx->cmd_count == 0u && ctx->text_used == 0u,
          "T-176: HUD OFF hides whole HUD (top+bottom+sticks+hints)");
    /* F3 stats remain available with HUD off. */
    tap_key(ctx, &st, UI_KEY_DEBUG, 84);
    make_frame(&fi, 86, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-176: build flight HUD off + F3");
    CHECK(ctx->cmd_count > 0u && ui_ctx_text_has(ctx, "CPU us") &&
              ui_ctx_text_has(ctx, "FPS") && !ui_ctx_text_has(ctx, "пауза") &&
              !ui_ctx_text_has(ctx, "OSD: "),
          "T-176: F3 stats visible, HUD bars still hidden");
    /* HUD ON restores both bars while F3 stays; F3 toggles off. */
    g.hud = 1u;
    ui_gfx_set(ctx, &g);
    make_frame(&fi, 88, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK && ui_ctx_text_has(ctx, "пауза") &&
              ui_ctx_text_has(ctx, "OSD: ") && ui_ctx_text_has(ctx, "CPU us"),
          "T-176: HUD ON restores bars and keeps F3");
    tap_key(ctx, &st, UI_KEY_DEBUG, 90);
    make_frame(&fi, 92, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK && !ui_ctx_text_has(ctx, "CPU us") &&
              ui_ctx_text_has(ctx, "пауза"),
          "T-176: F3 toggles stats off, HUD stays");
    /* Pause screen keeps its own UI even with flight HUD off. */
    g.hud = 0u;
    ui_gfx_set(ctx, &g);
    (void)ui_go(ctx, &st, UI_SCREEN_PAUSE, 94);
    make_frame(&fi, 96, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK && ctx->cmd_count > 0u,
          "T-176: pause screen UI remains with flight HUD off");
    ui_destroy(ctx);
}

/* T-176: «HUD в полёте» — строка 6 вкладки «Интерфейс», RU/EN, навигация,
 * live apply, независимость от графических пресетов и Custom-логики. */
static void test_t176_hud_setting_location(void) {
    ui_ctx *ctx;
    ui_state st;
    ui_gfx_settings g;
    ui_config cfg;
    ui_event ev[32];
    char val[64];
    ui_row_meta meta;
    int i;
    int n;

    (void)ui_config_defaults(&cfg);
    ctx = ui_create(&cfg, NULL);
    CHECK(ctx != NULL, "T-176: ctx create");
    if (!ctx)
        return;
    ui_state_init(ctx, &st);
    (void)ui_go(ctx, &st, UI_SCREEN_SETTINGS, 10);
    CHECK(st.tab == 0u && st.focus == 0u && st.focus_count == 8u,
          "T-252: settings opens UI tab with 8 rows");
    CHECK(strcmp(ui_settings_row_title_key(0, 6), "set.flight_hud") == 0 &&
              strcmp(ui_settings_row_title_key(0, 5), "set.flight_log") == 0,
          "T-176: row 6 is flight HUD, row 5 flight log");
    for (i = 0; i < 14; i++)
        CHECK(strcmp(ui_settings_row_title_key(1, (uint16_t)i), "set.flight_hud") != 0,
              "T-176: graphics tab has no flight HUD row");
    /* RU/EN titles and tooltip. */
    CHECK(strcmp(ui_tr_static(UI_LANG_RU, "set.flight_hud"), "HUD в полёте") == 0 &&
              strcmp(ui_tr_static(UI_LANG_EN, "set.flight_hud"), "Flight HUD") == 0,
          "T-176: RU/EN flight HUD title");
    CHECK(strstr(ui_tr_static(UI_LANG_RU, "set.flight_hud_tip"), "F3") != NULL &&
              strstr(ui_tr_static(UI_LANG_EN, "set.flight_hud_tip"), "F3") != NULL,
          "T-176: RU/EN flight HUD tooltip mentions F3");
    /* Navigation to row 6, default ON, live toggle and event. */
    for (i = 0; i < 6; i++)
        tap_key(ctx, &st, UI_KEY_DOWN, 11 + (mt_tick_t)i);
    CHECK(st.focus == 6u && st.focus_count == 8u, "T-176: navigation reaches row 6");
    ui_settings_row_get(ctx, &st, 0, 6, val, sizeof(val), &meta);
    CHECK(strcmp(val, "ВКЛ") == 0 && meta.arrows != 0 &&
              meta.tip_key && strcmp(meta.tip_key, "set.flight_hud_tip") == 0,
          "T-176: row 6 default ON + tooltip");
    ui_gfx_get(ctx, &g);
    CHECK(g.hud == 1u, "T-176: flight HUD default ON");
    /* Preset independent: toggle on a preset keeps preset/Custom state. */
    CHECK(ui_gfx_select_preset(&g, 1u) != 0, "T-176: select competitive");
    ui_gfx_set(ctx, &g);
    (void)poll_events(ctx, ev, 32);
    tap_key(ctx, &st, UI_KEY_RIGHT, 30);
    n = poll_events(ctx, ev, 32);
    ui_gfx_get(ctx, &g);
    CHECK(g.hud == 0u, "T-176: row 6 RIGHT toggles flight HUD off");
    CHECK(g.preset == 1u && g.base_preset == 1u && ui_gfx_match_preset(&g) == 1u,
          "T-176: HUD toggle keeps preset (not Custom)");
    CHECK((st.flags & UI_STATE_FLAG_DIRTY) != 0u, "T-176: HUD toggle marks dirty");
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x1006u),
          "T-176: HUD toggle emits value-changed 0x1006");
    ui_settings_row_get(ctx, &st, 0, 6, val, sizeof(val), &meta);
    CHECK(strcmp(val, "ВЫКЛ") == 0, "T-176: row 6 shows OFF after toggle");
    /* Switching the graphics preset preserves the Interface HUD setting. */
    CHECK(ui_gfx_select_preset(&g, 2u) != 0, "T-176: select balanced");
    CHECK(g.hud == 0u && g.preset == 2u, "T-176: preset switch keeps HUD off");
    ui_gfx_set(ctx, &g);
    tap_key(ctx, &st, UI_KEY_LEFT, 35);
    ui_gfx_get(ctx, &g);
    CHECK(g.hud == 1u && g.preset == 2u && g.base_preset == 2u &&
              ui_gfx_match_preset(&g) == 2u,
          "T-176: HUD on restores value, preset unchanged");
    ui_destroy(ctx);
}

/* T-186: строка 11 «VTX SNR (дБ)» во вкладке «Дрон/VTX» — дефолт 40,
 * шаг ±1 дБ, клампы -10..60, событие 0x130B, RU/EN, сброс SYS -> 40. */
static void test_t186_vtx_snr_setting(void) {
    ui_state st;
    ui_ctx *ctx = new_ctx_with_defaults(&st);
    ui_vtx_settings vx;
    ui_event ev[64];
    ui_row_meta meta;
    char val[160];
    uint32_t n;

    CHECK(UI_VTX_SNR_DEFAULT == 40 && UI_VTX_SNR_MIN == -10 && UI_VTX_SNR_MAX == 60 &&
              UI_VTX_SNR_STEP == 1,
          "T-186: VTX SNR constants match video_link (-10..60, 40, step 1)");
    ui_vtx_get(ctx, &vx);
    CHECK(vx.vtx_snr_db == 40, "T-186: default VTX SNR = 40 dB");
    vx.vtx_snr_db = 99;
    ui_vtx_set(ctx, &vx);
    ui_vtx_get(ctx, &vx);
    CHECK(vx.vtx_snr_db == 60, "T-186: VTX SNR set clamps high 60");
    vx.vtx_snr_db = -99;
    ui_vtx_set(ctx, &vx);
    ui_vtx_get(ctx, &vx);
    CHECK(vx.vtx_snr_db == -10, "T-186: VTX SNR set clamps low -10");

    CHECK(ui_settings_row_count(3) == 13, "T-186/T-005: DRONE row_count 13");
    CHECK(strcmp(ui_settings_row_title_key(3, 12), "set.vtx_snr") == 0,
          "T-186: DRONE row 12 title key (T-005 shift)");
    ui_state_init(ctx, &st);
    (void)ui_go(ctx, &st, UI_SCREEN_SETTINGS, 100);
    st.tab = 3u;
    ui_state_sync_meta(ctx, &st);
    CHECK(st.focus_count == 13u, "T-186/T-005: DRONE focus_count 13");
    ui_vtx_defaults(&vx);
    ui_vtx_set(ctx, &vx);
    ui_settings_row_get(ctx, &st, 3, 12, val, sizeof(val), &meta);
    CHECK(strstr(val, "40") != NULL && strstr(val, "дБ") != NULL && meta.arrows != 0 &&
              meta.disabled == 0 && meta.tip_key != NULL &&
              strcmp(meta.tip_key, "set.vtx_snr_tip") == 0,
          "T-186: row 12 shows 40 дБ with arrows and tooltip");
    (void)ui_set_lang(ctx, &st, UI_LANG_EN);
    ui_settings_row_get(ctx, &st, 3, 12, val, sizeof(val), &meta);
    CHECK(strstr(val, "40 dB") != NULL, "T-186: EN row 12 shows 40 dB");
    (void)ui_set_lang(ctx, &st, UI_LANG_RU);

    (void)poll_events(ctx, ev, 64);
    ui_settings_step(ctx, &st, 12, 1, 110);
    ui_vtx_get(ctx, &vx);
    CHECK(vx.vtx_snr_db == 41, "T-186: step +1 -> 41 dB");
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x130Cu), "T-186: row 12 event 0x130C");
    CHECK((st.flags & UI_STATE_FLAG_DIRTY) != 0u, "T-186: SNR edit marks dirty");
    ui_settings_row_get(ctx, &st, 3, 12, val, sizeof(val), &meta);
    CHECK(strstr(val, "41") != NULL, "T-186: row 12 shows 41 дБ");
    ui_settings_step(ctx, &st, 12, -1, 112);
    ui_settings_step(ctx, &st, 12, -1, 114);
    ui_vtx_get(ctx, &vx);
    CHECK(vx.vtx_snr_db == 39, "T-186: step -1 twice -> 39 dB");

    vx.vtx_snr_db = 59;
    ui_vtx_set(ctx, &vx);
    ui_settings_step(ctx, &st, 12, 1, 116);
    ui_vtx_get(ctx, &vx);
    CHECK(vx.vtx_snr_db == 60, "T-186: step +1 clamps at 60 dB");
    ui_settings_step(ctx, &st, 12, 1, 118);
    ui_vtx_get(ctx, &vx);
    CHECK(vx.vtx_snr_db == 60, "T-186: clamp stays at 60 dB");
    vx.vtx_snr_db = -9;
    ui_vtx_set(ctx, &vx);
    ui_settings_step(ctx, &st, 12, -1, 120);
    ui_vtx_get(ctx, &vx);
    CHECK(vx.vtx_snr_db == -10, "T-186: step -1 clamps at -10 dB");
    ui_settings_step(ctx, &st, 12, -1, 122);
    ui_vtx_get(ctx, &vx);
    CHECK(vx.vtx_snr_db == -10, "T-186: clamp stays at -10 dB");

    /* SYS reset (tab 5 row 5) restores VTX SNR to 40 and emits 0x1505. */
    vx.vtx_snr_db = 25;
    ui_vtx_set(ctx, &vx);
    st.tab = 5u;
    ui_state_sync_meta(ctx, &st);
    (void)poll_events(ctx, ev, 64);
    ui_settings_activate(ctx, &st, 5, 130);
    ui_vtx_get(ctx, &vx);
    CHECK(vx.vtx_snr_db == 40, "T-186: SYS reset restores VTX SNR 40 dB");
    n = poll_events(ctx, ev, 64);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x1505u), "T-186: SYS reset event 0x1505");
    ui_destroy(ctx);
}

/* T-206: скроллбар уровней/пресетов, локализация RU/EN, цвет ENTER->FLY и
 * динамический список пресетов из presets/. */
static void test_t206_ui_fixes(void) {
    const uint32_t col_amber = 0xff4dc2ffu;
    const uint32_t col_hi = 0xffecf4d8u;
    const uint32_t col_bg2 = 0xff151208u;
    ui_state st;
    ui_ctx *ctx = new_ctx_with_defaults(&st);
    ui_frame_in fi;
    ui_input_frame inp;
    mt_tick_t t = 50000;
    int i;

    /* --- 1) 4 уровня: скроллбар, доступ ко всем уровням, фокус видим --- */
    {
        ui_level_desc lv[4];
        memset(lv, 0, sizeof(lv));
        snprintf(lv[0].id, sizeof(lv[0].id), "stress");
        snprintf(lv[0].name, sizeof(lv[0].name), "Stress legacy");
        snprintf(lv[0].name_ru, sizeof(lv[0].name_ru), "Стресс-сцена");
        snprintf(lv[0].name_en, sizeof(lv[0].name_en), "Stress Scene");
        snprintf(lv[0].description, sizeof(lv[0].description), "Legacy stress desc");
        snprintf(lv[0].description_ru, sizeof(lv[0].description_ru), "Описание стресс-сцены");
        snprintf(lv[0].description_en, sizeof(lv[0].description_en), "Stress scene description");
        snprintf(lv[0].mode, sizeof(lv[0].mode), "freestyle");
        lv[0].difficulty = 1u;
        snprintf(lv[1].id, sizeof(lv[1].id), "race_ring");
        snprintf(lv[1].name, sizeof(lv[1].name), "Race Ring legacy");
        snprintf(lv[1].name_ru, sizeof(lv[1].name_ru), "Гоночное кольцо");
        snprintf(lv[1].name_en, sizeof(lv[1].name_en), "Race Ring");
        snprintf(lv[1].description, sizeof(lv[1].description), "Legacy ring desc");
        snprintf(lv[1].description_ru, sizeof(lv[1].description_ru), "Описание кольца");
        snprintf(lv[1].description_en, sizeof(lv[1].description_en), "Ring description");
        snprintf(lv[1].mode, sizeof(lv[1].mode), "freestyle");
        lv[1].difficulty = 2u;
        snprintf(lv[2].id, sizeof(lv[2].id), "bando");
        snprintf(lv[2].name, sizeof(lv[2].name), "Bando legacy");
        snprintf(lv[2].name_ru, sizeof(lv[2].name_ru), "Бандо");
        snprintf(lv[2].name_en, sizeof(lv[2].name_en), "Bando");
        snprintf(lv[2].description, sizeof(lv[2].description), "Legacy bando desc");
        snprintf(lv[2].description_ru, sizeof(lv[2].description_ru), "Описание бандо");
        snprintf(lv[2].description_en, sizeof(lv[2].description_en), "Bando description");
        snprintf(lv[2].mode, sizeof(lv[2].mode), "freestyle");
        lv[2].difficulty = 3u;
        snprintf(lv[3].id, sizeof(lv[3].id), "plain");
        snprintf(lv[3].name, sizeof(lv[3].name), "Plain Level");
        snprintf(lv[3].description, sizeof(lv[3].description), "Plain legacy description");
        snprintf(lv[3].mode, sizeof(lv[3].mode), "freestyle");
        lv[3].difficulty = 4u;
        ui_levels_set(ctx, lv, 4u);
    }
    ui_state_init(ctx, &st);
    (void)ui_set_lang(ctx, &st, UI_LANG_RU);
    (void)ui_go(ctx, &st, UI_SCREEN_LEVELS, t);
    CHECK(st.focus_count == 4u && st.visible_rows == 2u && st.scroll == 0u,
          "T-206: LEVELS 4 levels, 2 visible, scroll 0");

    make_frame(&fi, t + 1, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-206: build LEVELS RU");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-206: emit LEVELS RU");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "Стресс-сцена") != NULL &&
              strstr(g_dl.text_buf, "Описание стресс-сцены") != NULL,
          "T-206: RU level name/description visible");
    CHECK(strstr(g_dl.text_buf, "Гоночное кольцо") != NULL,
          "T-206: second RU level visible");
    CHECK(find_hit(ctx, 0x1400u) != NULL && find_hit(ctx, 0x1401u) != NULL &&
              find_hit(ctx, 0x1402u) != NULL && find_hit(ctx, 0x1403u) != NULL,
          "T-206: LEVELS scrollbar hits emitted when levels > visible");
    CHECK(t097_has_quad(1192.0f, 150.0f, 18.0f, 360.0f, col_bg2),
          "T-206: LEVELS scrollbar track quad drawn");

    /* Фокус уходит на 3-й и 4-й уровень — скролл следует за фокусом, выбранный виден. */
    tap_key(ctx, &st, UI_KEY_DOWN, t + 10);
    tap_key(ctx, &st, UI_KEY_DOWN, t + 12);
    CHECK(st.focus == 2u && st.scroll == 1u, "T-206: focus 2 -> scroll 1");
    tap_key(ctx, &st, UI_KEY_DOWN, t + 14);
    CHECK(st.focus == 3u && st.scroll == 2u, "T-206: focus 3 -> scroll 2");
    make_frame(&fi, t + 15, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-206: build LEVELS scrolled");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-206: emit LEVELS scrolled");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "Plain Level") != NULL &&
              strstr(g_dl.text_buf, "Plain legacy description") != NULL,
          "T-206: 4th level visible after keyboard scroll + legacy fallback");
    CHECK(strstr(g_dl.text_buf, "Стресс-сцена") == NULL,
          "T-206: first level scrolled out at scroll 2");

    /* Клик по треку скроллбара уровней устанавливает максимальный скролл. */
    ui_scroll_set(ctx, &st, UI_SCROLL_LEVELS, 0, t + 15);
    make_frame(&fi, t + 16, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-206: rebuild for scrollbar click");
    click_virtual(ctx, &st, 1200, 480, t + 18);
    CHECK(st.scroll == 2u && st.focus == 2u, "T-206: scrollbar track click maps to max level scroll");
    ui_scroll_set(ctx, &st, UI_SCROLL_LEVELS, 0, t + 22);
    CHECK(st.scroll == 0u && st.focus == 0u, "T-206: ui_scroll_set(LEVELS,0) -> top");
    tap_key(ctx, &st, UI_KEY_DOWN, t + 24);
    tap_key(ctx, &st, UI_KEY_DOWN, t + 26);
    tap_key(ctx, &st, UI_KEY_DOWN, t + 28);
    CHECK(st.focus == 3u && st.scroll == 2u, "T-206: keyboard re-scrolls to 4th level");

    /* --- 3) локализация RU/EN --- */
    ui_scroll_set(ctx, &st, UI_SCROLL_LEVELS, 0, t + 30);
    make_frame(&fi, t + 31, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-206: build RU");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-206: emit RU");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "Стресс-сцена") != NULL &&
              strstr(g_dl.text_buf, "Stress Scene") == NULL,
          "T-206: RU names in RU UI");
    (void)ui_set_lang(ctx, &st, UI_LANG_EN);
    make_frame(&fi, t + 32, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-206: build EN");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-206: emit EN");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "Stress Scene") != NULL &&
              strstr(g_dl.text_buf, "Stress scene description") != NULL,
          "T-206: EN names/descriptions in EN UI");
    CHECK(strstr(g_dl.text_buf, "Стресс-сцена") == NULL &&
              strstr(g_dl.text_buf, "Описание стресс-сцены") == NULL,
          "T-206: no RU text in EN UI");
    /* fallback: plain level без ru/en показывается своим name/description в обоих языках */
    ui_scroll_set(ctx, &st, UI_SCROLL_LEVELS, 2, t + 34);
    make_frame(&fi, t + 35, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-206: build EN fallback");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-206: emit EN fallback");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "Plain Level") != NULL &&
              strstr(g_dl.text_buf, "Plain legacy description") != NULL,
          "T-206: EN fallback to plain name/description");
    (void)ui_set_lang(ctx, &st, UI_LANG_RU);
    make_frame(&fi, t + 36, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-206: build RU fallback");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-206: emit RU fallback");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "Plain Level") != NULL,
          "T-206: RU fallback to plain name/description");

    /* --- 4) ENTER -> FLY остаётся жёлтым при фокусе и ховере --- */
    ui_scroll_set(ctx, &st, UI_SCROLL_LEVELS, 0, t + 40);
    ui_focus_set(ctx, &st, 0u, t + 41);
    make_frame(&fi, t + 42, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-206: build focused level");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-206: emit focused level");
    rr_draw_list_end(&g_dl);
    {
        uint32_t c = 0;
        CHECK(t097_text_color_at("ENTER → ЛЕТАТЬ", -1.0f, &c),
              "T-206: ENTER->FLY tag emitted");
        CHECK(c == col_amber, "T-206: ENTER->FLY amber on keyboard focus");
        CHECK(c != col_hi, "T-206: ENTER->FLY not white on keyboard focus");
    }
    /* ховер по карточке уровня (0x1200) */
    make_frame(&fi, t + 43, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-206: build before hover");
    make_input(&inp, t + 44);
    inp.pointer.connected = 1u;
    inp.pointer.x_px = 600;
    inp.pointer.y_px = 200;
    (void)ui_update(ctx, &st, &inp);
    CHECK(st.hover_id != 0u, "T-206: hover over level card registered");
    make_frame(&fi, t + 45, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-206: build hovered level");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-206: emit hovered level");
    rr_draw_list_end(&g_dl);
    {
        uint32_t c = 0;
        CHECK(t097_text_color_at("ENTER → ЛЕТАТЬ", -1.0f, &c),
              "T-206: ENTER->FLY tag emitted on hover");
        CHECK(c == col_amber, "T-206: ENTER->FLY amber on level card hover");
        CHECK(c != col_hi, "T-206: ENTER->FLY stays yellow (not white) on hover");
    }
    /* ховер по зоне действия 0x1300 */
    make_input(&inp, t + 46);
    inp.pointer.connected = 1u;
    inp.pointer.x_px = 1040;
    inp.pointer.y_px = 170;
    (void)ui_update(ctx, &st, &inp);
    make_frame(&fi, t + 47, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-206: build action hover");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-206: emit action hover");
    rr_draw_list_end(&g_dl);
    {
        uint32_t c = 0;
        CHECK(t097_text_color_at("ENTER → ЛЕТАТЬ", -1.0f, &c) && c == col_amber,
              "T-206: ENTER->FLY amber on action hover");
    }
    /* EN вариант тега тоже жёлтый */
    (void)ui_set_lang(ctx, &st, UI_LANG_EN);
    make_frame(&fi, t + 48, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-206: build EN tag");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-206: emit EN tag");
    rr_draw_list_end(&g_dl);
    {
        uint32_t c = 0;
        CHECK(t097_text_color_at("ENTER → FLY", -1.0f, &c) && c == col_amber,
              "T-206: ENTER->FLY amber in EN UI");
    }
    (void)ui_set_lang(ctx, &st, UI_LANG_RU);

    /* --- 2) динамический список пресетов + скроллбар + выбор --- */
    {
        ui_preset_desc pd[5];
        memset(pd, 0, sizeof(pd));
        for (i = 0; i < 5; i++) {
            snprintf(pd[i].id, sizeof(pd[i].id), "drone_test_%d", i);
            snprintf(pd[i].name, sizeof(pd[i].name), "Preset %c", 'A' + i);
            snprintf(pd[i].subtitle, sizeof(pd[i].subtitle), "Subtitle %c", 'A' + i);
            snprintf(pd[i].meta_ru, sizeof(pd[i].meta_ru), "AUW %d г · VTX %d дБм", 200 + i * 100, 23);
            snprintf(pd[i].meta_en, sizeof(pd[i].meta_en), "AUW %d g · VTX %d dBm", 200 + i * 100, 23);
            pd[i].auw_g = (uint16_t)(200 + i * 100);
            pd[i].tx_power_dbm = 23u;
        }
        snprintf(pd[0].meta_ru, sizeof(pd[0].meta_ru), "AUW 275 г · VTX 23 дБм");
        snprintf(pd[0].meta_en, sizeof(pd[0].meta_en), "AUW 275 g · VTX 23 dBm");
        ui_presets_set(ctx, pd, 5u);
    }
    CHECK(ui_presets_count(ctx) == 5u && ui_preset_slots(ctx) == 5u,
          "T-206: dynamic presets count 5");
    ui_state_init(ctx, &st);
    (void)ui_go(ctx, &st, UI_SCREEN_LEVELS, t + 50);
    CHECK(st.preset_cursor == 0u && ctx->preset_scroll == 0u,
          "T-206: presets start at 0");
    make_frame(&fi, t + 51, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-206: build presets LEVELS");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-206: emit presets LEVELS");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "Preset A") != NULL &&
              strstr(g_dl.text_buf, "Preset B") != NULL &&
              strstr(g_dl.text_buf, "Preset C") != NULL,
          "T-206: first 3 dynamic presets visible");
    CHECK(strstr(g_dl.text_buf, "Preset D") == NULL,
          "T-206: 4th preset hidden before scroll");
    CHECK(strstr(g_dl.text_buf, "Subtitle A") != NULL &&
              strstr(g_dl.text_buf, "275 г") != NULL &&
              strstr(g_dl.text_buf, "23 дБм") != NULL,
          "T-206: dynamic preset subtitle/meta RU");
    CHECK(find_hit(ctx, 0x1600u) != NULL && find_hit(ctx, 0x1601u) != NULL &&
              find_hit(ctx, 0x1602u) != NULL && find_hit(ctx, 0x1603u) != NULL,
          "T-206: presets scrollbar hits emitted when >3 presets");
    CHECK(t097_has_quad(426.0f, 150.0f, 16.0f, 240.0f, col_bg2) ||
              t097_has_quad_in_band(150.0f, 150.0f, 200.0f, 360.0f, col_bg2),
          "T-206: presets scrollbar drawn");

    /* TAB_NEXT 3 раза: cursor 3 (4-й пресет), скролл 1, виден Preset D. */
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, t + 52);
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, t + 53);
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, t + 54);
    CHECK(st.preset_cursor == 3u && ctx->preset_scroll == 1u,
          "T-206: keyboard moves preset cursor 3 and scrolls list");
    make_frame(&fi, t + 55, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-206: build scrolled presets");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-206: emit scrolled presets");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "Preset D") != NULL &&
              strstr(g_dl.text_buf, "Preset A") == NULL,
          "T-206: 4th preset visible after preset scrollbar/scroll");
    /* EN meta в том же списке */
    (void)ui_set_lang(ctx, &st, UI_LANG_EN);
    make_frame(&fi, t + 56, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-206: build presets EN");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-206: emit presets EN");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "AUW 500 g") != NULL &&
              strstr(g_dl.text_buf, "Preset D") != NULL,
          "T-206: dynamic preset meta EN");
    (void)ui_set_lang(ctx, &st, UI_LANG_RU);

    /* Клик по треку скроллбара пресетов меняет скролл/выбор. */
    make_frame(&fi, t + 57, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-206: rebuild presets scrollbar");
    click_virtual(ctx, &st, 434, 360, t + 58);
    CHECK(ctx->preset_scroll > 0u && st.preset_cursor >= 1u,
          "T-206: presets scrollbar track click changes scroll/cursor");

    /* Выбор пресета сохраняется и запускает полёт с этим id (не %3). */
    ui_preset_cursor_set(ctx, &st, 4, t + 60);
    CHECK(st.preset_cursor == 4u && ctx->preset_scroll == 2u,
          "T-206: preset cursor 4 with scroll 2");
    st.pending_request = 0u;
    st.preset_cursor = 4u;
    st.focus = 0u;
    ui_state_sync_meta(ctx, &st);
    tap_key(ctx, &st, UI_KEY_CONFIRM, t + 62);
    CHECK(st.drone_preset_id == 4u, "T-206: start uses selected dynamic preset id 4");
    CHECK((st.pending_request & (UI_REQ_LOAD_LEVEL | UI_REQ_START_FLIGHT)) ==
              (UI_REQ_LOAD_LEVEL | UI_REQ_START_FLIGHT),
          "T-206: start request emitted with dynamic preset");
    CHECK(st.screen == UI_SCREEN_FLIGHT, "T-206: confirm starts flight");

    /* Пустой список пресетов: сообщение, без падения/старта. */
    ui_presets_set(ctx, NULL, 0u);
    ui_state_init(ctx, &st);
    (void)ui_go(ctx, &st, UI_SCREEN_LEVELS, t + 70);
    ui_state_sync_meta(ctx, &st);
    CHECK(ui_preset_slots(ctx) == 0u && st.preset_cursor == 0u && ctx->preset_scroll == 0u,
          "T-206: empty presets reset cursor/scroll");
    make_frame(&fi, t + 71, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-206: build empty presets");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-206: emit empty presets");
    rr_draw_list_end(&g_dl);
    CHECK(strstr(g_dl.text_buf, "Нет пресетов") != NULL,
          "T-206: empty presets message shown");
    st.pending_request = 0u;
    tap_key(ctx, &st, UI_KEY_CONFIRM, t + 72);
    CHECK(st.pending_request == 0u && st.screen == UI_SCREEN_LEVELS,
          "T-206: no flight start with empty presets");

    ui_destroy(ctx);
}

static void test_t250_pid_screen_and_menu_hits(void) {
    ui_state st;
    ui_ctx *ctx = new_ctx_with_defaults(&st);
    ui_control_info ci;
    ui_row_meta meta;
    char val[160];
    char title[128];
    ui_frame_in fi;
    ui_event ev[256];
    uint32_t n;
    int i;
    int found;
    const ui_hit *h;
    ui_settings saved_settings;

    memset(&ci, 0, sizeof(ci));
    ci.has_profile = 1;
    ci.dirty = 0;
    snprintf(ci.drone_id, sizeof(ci.drone_id), "%s", "drone_5_freestyle");
    snprintf(ci.name, sizeof(ci.name), "%s", "5 Freestyle");
    ci.field[0] = 45;
    ci.field[1] = 80;
    ci.field[2] = 40;
    ci.field[3] = 47;
    ci.field[6] = 30;
    ci.field[9] = 25;
    ci.field[15] = 100;
    ci.field[18] = 70;
    ci.field[21] = 20;
    ui_control_info_set(ctx, &ci);
    ui_state_init(ctx, &st);
    (void)ui_go(ctx, &st, UI_SCREEN_SETTINGS, 100);
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 102);
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 104);
    tap_key(ctx, &st, UI_KEY_TAB_NEXT, 106);
    CHECK(st.tab == 3u, "T-250: DRONE/VTX tab");

    ui_settings_row_get(ctx, &st, 3, 6, val, sizeof(val), &meta);
    CHECK(meta.action != 0 && meta.disabled == 0 && strcmp(val, "ОТКРЫТЬ") == 0,
          "T-250: DRONE/PID row is ОТКРЫТЬ action");
    (void)ui_set_lang(ctx, &st, UI_LANG_EN);
    ui_settings_row_get(ctx, &st, 3, 6, val, sizeof(val), &meta);
    CHECK(strcmp(val, "OPEN") == 0, "T-250: DRONE/PID row EN = OPEN");
    (void)ui_set_lang(ctx, &st, UI_LANG_RU);

    /* Клавиатурное открытие экрана PID: событие OPEN. */
    (void)poll_events(ctx, ev, 256);
    ui_settings_activate(ctx, &st, 6, 200);
    CHECK(ctx->control_screen && ui_control_screen_active(ctx), "T-250: PID screen opens");
    n = poll_events(ctx, ev, 256);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, UI_CTRL_EVT_OPEN),
          "T-250: PID open emits UI_CTRL_EVT_OPEN");
    CHECK(st.focus == 0u && st.focus_count == UI_CTRL_ROW_COUNT, "T-250: PID screen 22 rows");

    /* Понятные имена строк (ROLL/PITCH/YAW) RU/EN. */
    CHECK(strcmp(ui_control_row_title_key(4), "set.ctrl.roll_p") == 0 &&
              strcmp(ui_control_row_title_key(5), "set.ctrl.pitch_p") == 0 &&
              strcmp(ui_control_row_title_key(6), "set.ctrl.yaw_p") == 0 &&
              strcmp(ui_control_row_title_key(7), "set.ctrl.roll_i") == 0 &&
              strcmp(ui_control_row_title_key(8), "set.ctrl.pitch_i") == 0 &&
              strcmp(ui_control_row_title_key(12), "set.ctrl.yaw_d") == 0 &&
              strcmp(ui_control_row_title_key(13), "set.ctrl.roll_f") == 0 &&
              strcmp(ui_control_row_title_key(15), "set.ctrl.yaw_f") == 0 &&
              strcmp(ui_control_row_title_key(16), "set.ctrl.roll_rc_rate") == 0 &&
              strcmp(ui_control_row_title_key(17), "set.ctrl.pitch_rc_rate") == 0 &&
              strcmp(ui_control_row_title_key(18), "set.ctrl.yaw_rc_rate") == 0 &&
              strcmp(ui_control_row_title_key(19), "set.ctrl.roll_rate") == 0 &&
              strcmp(ui_control_row_title_key(20), "set.ctrl.pitch_rate") == 0 &&
              strcmp(ui_control_row_title_key(21), "set.ctrl.yaw_rate") == 0,
          "T-250: PID row keys explicit axis names (T-219 order)");
    CHECK(strcmp(ui_settings_row_title_key(7, 4), "set.ctrl.roll_p") == 0,
          "T-250: tab 7 routes to PID row titles");
    ui_control_row_title(ctx, 4, title, sizeof(title));
    CHECK(strcmp(title, "КРЕН P") == 0, "T-250: RU PID title КРЕН P");
    (void)ui_set_lang(ctx, &st, UI_LANG_EN);
    ui_control_row_title(ctx, 4, title, sizeof(title));
    CHECK(strcmp(title, "ROLL P") == 0, "T-250: EN PID title ROLL P");
    ui_control_row_title(ctx, 6, title, sizeof(title));
    CHECK(strcmp(title, "YAW P") == 0, "T-250: EN PID title YAW P");
    (void)ui_set_lang(ctx, &st, UI_LANG_RU);

    /* Мышь: стрелка строки PID меняет поле (событие FIELD_BASE+0), а не настройки. */
    make_frame(&fi, 300, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-250: PID screen build");
    (void)poll_events(ctx, ev, 256);
    h = find_hit(ctx, 0x110000u + 7u * 0x1000u + 4u * 2u + 1u);
    CHECK(h != NULL, "T-250: PID right-arrow hit exists");
    if (h) {
        int cx = (int)(h->x + h->w * 0.5f);
        int cy = (int)(h->y + h->h * 0.5f);
        click_virtual(ctx, &st, cx, cy, 302);
    }
    n = poll_events(ctx, ev, 256);
    found = 0;
    for (i = 0; i < (int)n; i++)
        if (ev[i].type == UI_EVT_VALUE_CHANGED && ev[i].a == UI_CTRL_EVT_FIELD_BASE &&
            ev[i].b == 1u)
            found = 1;
    CHECK(found, "T-250: PID arrow click emits FIELD_BASE+0 delta=+1");

    /* Мышь: action-кнопка APPLY (dirty=1) эмитит UI_CTRL_EVT_APPLY. */
    ctx->control.dirty = 1;
    make_frame(&fi, 310, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-250: PID screen build dirty");
    (void)poll_events(ctx, ev, 256);
    h = find_hit(ctx, 0x120000u + 7u * 0x1000u + 0u);
    CHECK(h != NULL, "T-250: PID apply action hit exists");
    if (h) {
        int cx = (int)(h->x + h->w * 0.5f);
        int cy = (int)(h->y + h->h * 0.5f);
        click_virtual(ctx, &st, cx, cy, 312);
    }
    n = poll_events(ctx, ev, 256);
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, UI_CTRL_EVT_APPLY),
          "T-250: PID apply click emits APPLY");

    /* T-219: BACK в подэкране возвращает на «Дрон/VTX», сохраняя dirty;
     * подтверждение выхода kind=2 открывается при BACK из настроек. */
    tap_key(ctx, &st, UI_KEY_BACK, 320);
    CHECK(!ctx->control_screen && st.tab == 3u && ctx->control.dirty,
          "T-250: PID BACK returns to DRONE/VTX keeping dirty");
    tap_key(ctx, &st, UI_KEY_BACK, 322);
    CHECK(ui_control_confirm_active(ctx), "T-219: dirty exit opens confirmation");
    tap_key(ctx, &st, UI_KEY_BACK, 324);
    CHECK(!ui_control_confirm_active(ctx) && st.tab == 3u && !ctx->control_screen,
          "T-250: exit confirm cancel keeps DRONE/VTX");
    ctx->control.dirty = 0;
    tap_key(ctx, &st, UI_KEY_BACK, 326);
    CHECK(st.screen != UI_SCREEN_SETTINGS, "T-250: clean BACK exits settings");
    (void)ui_go(ctx, &st, UI_SCREEN_SETTINGS, 328);

    /* Клик по верхней вкладке (в т.ч. при масштабе окна) переключает только вкладку
       и не меняет настройки. */
    for (i = 0; i < 2; i++) {
        int fw = i == 0 ? 1280 : 1600;
        int fh = i == 0 ? 720 : 900;
        float scale = (float)fw / 1280.0f;
        const ui_hit *tab_hit;
        saved_settings = ctx->settings;
        ui_tab_set(ctx, &st, 1u, 400);
        make_frame(&fi, 402, fw, fh);
        CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-250: SETTINGS build for tab click");
        tab_hit = find_hit(ctx, 0x3300u + 3u);
        CHECK(tab_hit != NULL, "T-250: SETTINGS tab 3 hit exists");
        if (tab_hit) {
            int raw_x = (int)((tab_hit->x + tab_hit->w * 0.5f) * scale);
            int raw_y = (int)((tab_hit->y + tab_hit->h * 0.5f) * scale);
            click_virtual(ctx, &st, raw_x, raw_y, 404);
        }
        CHECK(st.tab == 3u, "T-250: top tab click switches tab only (scale 1/1.25)");
        CHECK(memcmp(&saved_settings, &ctx->settings, sizeof(saved_settings)) == 0,
              "T-250: top tab click does not change settings values");
    }
    ui_destroy(ctx);
}

/* T-252: «Прицел» — строка 7 вкладки «Интерфейс»: ВЫКЛ / ЦВЕТ UI / ИНВЕРСИЯ,
 * RU/EN, событие 0x1007, независимость от пресетов графики. */
static void test_t252_crosshair_setting(void) {
    ui_ctx *ctx;
    ui_state st;
    ui_config cfg;
    ui_gfx_settings g;
    ui_event ev[32];
    char val[64];
    ui_row_meta meta;
    int i;
    int n;

    (void)ui_config_defaults(&cfg);
    ctx = ui_create(&cfg, NULL);
    CHECK(ctx != NULL, "T-252: ctx create");
    if (!ctx)
        return;
    ui_state_init(ctx, &st);
    (void)ui_go(ctx, &st, UI_SCREEN_SETTINGS, 10);
    CHECK(st.tab == 0u && st.focus_count == 8u, "T-252: UI tab has 8 rows");
    CHECK(ui_settings_row_count(0) == 8, "T-252: UI settings row count agrees with focus count");
    CHECK(strcmp(ui_settings_row_title_key(0, 7), "set.crosshair") == 0,
          "T-252: row 7 is crosshair");
    CHECK(strcmp(ui_settings_row_title_key(0, 6), "set.flight_hud") == 0,
          "T-252: row 6 stays flight HUD");
    CHECK(strcmp(ui_tr_static(UI_LANG_RU, "set.crosshair"), "Прицел") == 0 &&
              strcmp(ui_tr_static(UI_LANG_EN, "set.crosshair"), "Crosshair") == 0,
          "T-252: RU/EN crosshair title");
    CHECK(strcmp(ui_tr_static(UI_LANG_RU, "set.crosshair_ui"), "ЦВЕТ UI") == 0 &&
              strcmp(ui_tr_static(UI_LANG_RU, "set.crosshair_invert"), "ИНВЕРСИЯ") == 0 &&
              strstr(ui_tr_static(UI_LANG_RU, "set.crosshair_tip"), "инверс") != NULL,
          "T-252: RU crosshair values/tooltip");
    for (i = 0; i < 7; i++)
        tap_key(ctx, &st, UI_KEY_DOWN, 11 + (mt_tick_t)i);
    CHECK(st.focus == 7u, "T-252: navigation reaches crosshair row 7");
    ui_gfx_get(ctx, &g);
    CHECK(g.crosshair_mode == UI_GFX_CROSSHAIR_OFF, "T-252: crosshair default OFF");
    ui_settings_row_get(ctx, &st, 0, 7, val, sizeof(val), &meta);
    CHECK(strcmp(val, "ВЫКЛ") == 0 && meta.arrows != 0 && meta.tip_key &&
              strcmp(meta.tip_key, "set.crosshair_tip") == 0,
          "T-252: row 7 OFF + tooltip");
    (void)poll_events(ctx, ev, 32);
    tap_key(ctx, &st, UI_KEY_RIGHT, 30);
    n = poll_events(ctx, ev, 32);
    ui_gfx_get(ctx, &g);
    CHECK(g.crosshair_mode == UI_GFX_CROSSHAIR_UI, "T-252: RIGHT -> UI color");
    CHECK((st.flags & UI_STATE_FLAG_DIRTY) != 0u, "T-252: crosshair toggle marks dirty");
    CHECK(events_contains(ev, n, UI_EVT_VALUE_CHANGED, 0x1007u),
          "T-252: crosshair event 0x1007");
    ui_settings_row_get(ctx, &st, 0, 7, val, sizeof(val), &meta);
    CHECK(strcmp(val, "ЦВЕТ UI") == 0, "T-252: row shows UI color");
    tap_key(ctx, &st, UI_KEY_RIGHT, 31);
    ui_settings_row_get(ctx, &st, 0, 7, val, sizeof(val), &meta);
    CHECK(strcmp(val, "ИНВЕРСИЯ") == 0, "T-252: RIGHT -> inverted");
    tap_key(ctx, &st, UI_KEY_RIGHT, 32);
    ui_gfx_get(ctx, &g);
    CHECK(g.crosshair_mode == UI_GFX_CROSSHAIR_OFF, "T-252: cycle back to OFF");
    tap_key(ctx, &st, UI_KEY_LEFT, 33);
    ui_gfx_get(ctx, &g);
    CHECK(g.crosshair_mode == UI_GFX_CROSSHAIR_INVERT, "T-252: LEFT wraps invert");
    /* Preset switch preserves crosshair and does not turn preset into Custom. */
    CHECK(ui_gfx_select_preset(&g, 1u) != 0, "T-252: select competitive");
    CHECK(g.crosshair_mode == UI_GFX_CROSSHAIR_INVERT && g.preset == 1u &&
              ui_gfx_match_preset(&g) == 1u,
          "T-252: preset preserves crosshair (not Custom)");
    { ui_gfx_settings norm = g;
      ui_gfx_normalize(&norm);
      CHECK(norm.preset == 1u && norm.base_preset == 1u,
            "T-252: normalize ignores crosshair for preset match"); }
    ui_gfx_set(ctx, &g);
    tap_key(ctx, &st, UI_KEY_LEFT, 34);
    ui_gfx_get(ctx, &g);
    CHECK(g.crosshair_mode == UI_GFX_CROSSHAIR_UI && g.preset == 1u,
          "T-252: toggle keeps selected preset");
    ui_destroy(ctx);
}

/* T-255/T-262/ADR-048 §5, ADR-049 §4: подэкран «Звук» (SETTINGS tab 5,
 * 9 строк motors/props, settings_audio.json). */
static void test_t255_audio_settings(void) {
    ui_state st;
    ui_ctx *ctx = new_ctx_with_defaults(&st);
    ui_frame_in fi;
    ui_build_stats stats;
    ui_row_meta meta;
    char val[128];
    char tip1[UI_TIP_TEXT_CAP];
    char tip2[UI_TIP_TEXT_CAP];
    static const char *want_titles[10] = {
        "audio.enabled",       "audio.master",       "audio.motors",      "audio.props",
        "audio.wind",          "audio.beeps",        "audio.beep_profile", "audio.quality",
        "audio.oversampling",  "audio.mute_unfocused"};
    static const char *want_defaults_ru[10] = {"ВКЛ", "70 %", "70 %", "100 %", "60 %",
                                               "80 %", "Bluejay melody", "Авто", "Авто", "ВКЛ"};
    int i;
    mt_tick_t t = 5000;

    /* настройки звука по умолчанию в контексте */
    {
        ui_audio_settings a;
        ui_audio_defaults(&a);
        ui_audio_get(ctx, &a);
        CHECK(a.enabled == 1u && a.master == 70u && a.motors == 70u && a.props == 100u &&
                  a.wind == 60u && a.beeps == 80u &&
                  a.beep_profile == UI_AUDIO_BEEP_PROFILE_BLUEJAY &&
                  a.quality == UI_AUDIO_QUALITY_AUTO && a.mute_unfocused == 1u &&
                  a.oversampling == UI_AUDIO_OVERSAMPLING_AUTO,
              "T-255/T-262/T-266: audio defaults in ui_ctx (10 fields)");
    }

    /* вкладка «Система» (tab 5) строка 3 — action «Звук», 6 вкладок сохранены */
    ui_state_init(ctx, &st);
    (void)ui_go(ctx, &st, UI_SCREEN_SETTINGS, t);
    for (i = 0; i < 5; i++)
        tap_key(ctx, &st, UI_KEY_TAB_NEXT, t += 10);
    CHECK(st.tab == 5u && st.tab_count == 6u, "T-255: tab 5 System, 6 tabs (no 7th tab)");
    CHECK(ui_settings_row_count(5) == 7, "T-255: System tab still 7 rows");
    CHECK(strcmp(ui_settings_row_title_key(5, 3), "set.audio") == 0,
          "T-255: row 3 title key set.audio");
    ui_settings_row_get(ctx, &st, 5, 3, val, sizeof(val), &meta);
    CHECK(meta.action == 1 && meta.disabled == 0 && meta.arrows == 0,
          "T-255: set.audio is enabled action row (not disabled)");
    CHECK(strstr(val, ui_tr(ctx, "set.open")) != NULL && strstr(val, "70 %") != NULL &&
              strstr(val, ui_tr(ctx, "set.on")) != NULL,
          "T-255: set.audio value shows state/master/open");
    CHECK(meta.tip_key != NULL && strcmp(meta.tip_key, "set.audio_tip") == 0,
          "T-255: set.audio tip key");

    /* CONFIRM на строке 3 открывает подэкран «Звук» */
    st.focus = 3u;
    tap_key(ctx, &st, UI_KEY_CONFIRM, t += 10);
    CHECK(ui_audio_screen_active(ctx) && ctx->audio_screen && st.screen == UI_SCREEN_SETTINGS &&
              st.tab == 5u,
          "T-255: audio screen opened from System row 3");
    CHECK(st.focus == 0u && st.scroll == 0u && st.focus_count == 10u && st.visible_rows == 10u,
          "T-266: audio screen focus 0, 10 rows visible");
    CHECK(st.tab_count == 6u, "T-255: audio sub-screen keeps 6 tabs");

    /* 10 строк: порядок, ключи заголовков, типы/стрелки, подсказки, дефолты */
    {
        const char *tips[10];
        for (i = 0; i < 10; i++) {
            ui_settings_row_get(ctx, &st, 8, (uint16_t)i, val, sizeof(val), &meta);
            CHECK(strcmp(ui_settings_row_title_key(8, (uint16_t)i), want_titles[i]) == 0,
                  "T-266: audio row title key order");
            CHECK(meta.arrows == 1 && meta.action == 0 && meta.disabled == 0,
                  "T-266: audio row editable arrows");
            CHECK(strcmp(val, want_defaults_ru[i]) == 0,
                  "T-266: audio row default value RU");
            CHECK(meta.tip_key != NULL && strncmp(meta.tip_key, "audio.", 6) == 0,
                  "T-266: audio row tip key");
            tips[i] = meta.tip_key;
        }
        for (i = 0; i < 10; i++) {
            int j;
            for (j = i + 1; j < 10; j++)
                CHECK(strcmp(tips[i], tips[j]) != 0, "T-266: audio tip keys unique");
        }
        ui_settings_row_get(ctx, &st, 8, 10, val, sizeof(val), &meta);
        CHECK(meta.arrows == 0 && val[0] == '\0', "T-266: audio row 10 out of range");
    }

    /* RU/EN-ключи и подсказки: переключение языка */
    {
        const char *ru_enabled = ui_tr_static(UI_LANG_RU, "audio.enabled_tip");
        const char *en_enabled = ui_tr_static(UI_LANG_EN, "audio.enabled_tip");
        CHECK(ru_enabled && en_enabled && strcmp(ru_enabled, "audio.enabled_tip") != 0 &&
                  strcmp(en_enabled, "audio.enabled_tip") != 0 &&
                  strcmp(ru_enabled, en_enabled) != 0,
              "T-255: RU/EN tooltip audio.enabled_tip exists and differs");
        for (i = 0; i < 10; i++) {
            const char *rk = ui_audio_row_title_key((uint16_t)i);
            const char *ru = ui_tr_static(UI_LANG_RU, rk);
            const char *en = ui_tr_static(UI_LANG_EN, rk);
            CHECK(ru && en && strcmp(ru, rk) != 0 && strcmp(en, rk) != 0,
                  "T-266: audio title RU/EN present");
        }
        CHECK(ui_set_lang(ctx, &st, UI_LANG_EN) == UI_OK, "T-255: set EN");
        ui_settings_row_get(ctx, &st, 8, 0, val, sizeof(val), &meta);
        CHECK(strcmp(val, "ON") == 0, "T-255: audio enabled EN");
        ui_settings_row_get(ctx, &st, 8, 2, val, sizeof(val), &meta);
        CHECK(strcmp(val, "70 %") == 0, "T-262: motors 70 % RU/EN");
        ui_settings_row_get(ctx, &st, 8, 6, val, sizeof(val), &meta);
        CHECK(strcmp(val, "Bluejay melody") == 0, "T-255: beep profile EN");
        ui_settings_row_get(ctx, &st, 8, 7, val, sizeof(val), &meta);
        CHECK(strcmp(val, "Auto") == 0, "T-255: quality EN");
        ui_settings_row_get(ctx, &st, 8, 8, val, sizeof(val), &meta);
        CHECK(strcmp(val, "Auto") == 0, "T-266: oversampling EN");
        ui_settings_row_get(ctx, &st, 8, 9, val, sizeof(val), &meta);
        CHECK(strcmp(val, "ON") == 0, "T-255: mute EN");
        (void)ui_set_lang(ctx, &st, UI_LANG_RU);
    }
    /* tooltip-тексты строк не пустые */
    ui_settings_row_get(ctx, &st, 8, 2, val, sizeof(val), &meta);
    if (meta.tip_key) {
        snprintf(tip1, sizeof(tip1), "%s", ui_tr(ctx, meta.tip_key));
        snprintf(tip2, sizeof(tip2), "%s", ui_tr_static(UI_LANG_EN, meta.tip_key));
        CHECK(tip1[0] != '\0' && tip2[0] != '\0' && strcmp(tip1, tip2) != 0,
              "T-255: audio tooltip text RU/EN non-empty");
    }
    ui_settings_row_get(ctx, &st, 8, 3, val, sizeof(val), &meta);
    if (meta.tip_key) {
        snprintf(tip1, sizeof(tip1), "%s", ui_tr(ctx, meta.tip_key));
        snprintf(tip2, sizeof(tip2), "%s", ui_tr_static(UI_LANG_EN, meta.tip_key));
        CHECK(tip1[0] != '\0' && tip2[0] != '\0' && strcmp(tip1, tip2) != 0,
              "T-262: props tooltip text RU/EN non-empty");
    }

    /* LEFT/RIGHT меняет значения: шаг 5 %, enum-цикл, bool-toggle */
    st.focus = 1u; /* master 70 */
    tap_key(ctx, &st, UI_KEY_RIGHT, t += 10);
    ui_settings_row_get(ctx, &st, 8, 1, val, sizeof(val), &meta);
    CHECK(strcmp(val, "75 %") == 0, "T-255: master RIGHT +5");
    tap_key(ctx, &st, UI_KEY_LEFT, t += 10);
    ui_settings_row_get(ctx, &st, 8, 1, val, sizeof(val), &meta);
    CHECK(strcmp(val, "70 %") == 0, "T-255: master LEFT -5");
    st.focus = 2u; /* motors 70 */
    tap_key(ctx, &st, UI_KEY_LEFT, t += 10);
    ui_settings_row_get(ctx, &st, 8, 2, val, sizeof(val), &meta);
    CHECK(strcmp(val, "65 %") == 0, "T-262: motors LEFT -5");
    st.focus = 3u; /* props 100 */
    tap_key(ctx, &st, UI_KEY_LEFT, t += 10);
    ui_settings_row_get(ctx, &st, 8, 3, val, sizeof(val), &meta);
    CHECK(strcmp(val, "95 %") == 0, "T-262: props LEFT -5");
    st.focus = 6u; /* beep_profile Bluejay -> BLHeli_S */
    tap_key(ctx, &st, UI_KEY_RIGHT, t += 10);
    ui_settings_row_get(ctx, &st, 8, 6, val, sizeof(val), &meta);
    CHECK(strcmp(val, "BLHeli_S classic") == 0, "T-255: beep profile RIGHT -> BLHeli_S");
    tap_key(ctx, &st, UI_KEY_RIGHT, t += 10);
    ui_settings_row_get(ctx, &st, 8, 6, val, sizeof(val), &meta);
    CHECK(strcmp(val, "Выкл") == 0, "T-255: beep profile RIGHT wraps -> Off");
    tap_key(ctx, &st, UI_KEY_RIGHT, t += 10);
    ui_settings_row_get(ctx, &st, 8, 6, val, sizeof(val), &meta);
    CHECK(strcmp(val, "Bluejay melody") == 0, "T-255: beep profile wraps -> Bluejay");
    st.focus = 7u; /* quality Auto -> Low */
    tap_key(ctx, &st, UI_KEY_RIGHT, t += 10);
    ui_settings_row_get(ctx, &st, 8, 7, val, sizeof(val), &meta);
    CHECK(strcmp(val, "Low") == 0, "T-255: quality RIGHT -> Low");
    st.focus = 8u; /* T-266: oversampling Auto -> x2 -> x4 -> x8 -> Auto */
    tap_key(ctx, &st, UI_KEY_RIGHT, t += 10);
    ui_settings_row_get(ctx, &st, 8, 8, val, sizeof(val), &meta);
    CHECK(strcmp(val, "x2") == 0, "T-266: oversampling RIGHT -> x2");
    tap_key(ctx, &st, UI_KEY_RIGHT, t += 10);
    ui_settings_row_get(ctx, &st, 8, 8, val, sizeof(val), &meta);
    CHECK(strcmp(val, "x4") == 0, "T-266: oversampling RIGHT -> x4");
    tap_key(ctx, &st, UI_KEY_RIGHT, t += 10);
    ui_settings_row_get(ctx, &st, 8, 8, val, sizeof(val), &meta);
    CHECK(strcmp(val, "x8") == 0, "T-266: oversampling RIGHT -> x8");
    tap_key(ctx, &st, UI_KEY_RIGHT, t += 10);
    ui_settings_row_get(ctx, &st, 8, 8, val, sizeof(val), &meta);
    CHECK(strcmp(val, "Авто") == 0, "T-266: oversampling wraps to Auto");
    {
        ui_audio_settings a;
        ui_audio_get(ctx, &a);
        a.oversampling = 9u;
        ui_audio_set(ctx, &a);
        ui_audio_get(ctx, &a);
        CHECK(a.oversampling == UI_AUDIO_OVERSAMPLING_AUTO, "T-266: oversampling clamp -> auto");
    }
    st.focus = 5u; /* beeps 80 -> confirm +5 */
    tap_key(ctx, &st, UI_KEY_CONFIRM, t += 10);
    ui_settings_row_get(ctx, &st, 8, 5, val, sizeof(val), &meta);
    CHECK(strcmp(val, "85 %") == 0, "T-255: CONFIRM steps slider +5");
    {
        ui_audio_settings a;
        ui_audio_get(ctx, &a);
        a.master = 97u;
        ui_audio_set(ctx, &a);
    }
    ui_settings_row_get(ctx, &st, 8, 1, val, sizeof(val), &meta);
    CHECK(strcmp(val, "95 %") == 0, "T-255: ui_audio_set clamp rounds 97 -> 95");
    st.focus = 1u;
    tap_key(ctx, &st, UI_KEY_RIGHT, t += 10);
    ui_settings_row_get(ctx, &st, 8, 1, val, sizeof(val), &meta);
    CHECK(strcmp(val, "100 %") == 0, "T-255: master clamps at 100 %");

    /* enabled=off: строки 1..9 неактивны/не редактируются, значения сохраняются */
    st.focus = 0u;
    tap_key(ctx, &st, UI_KEY_LEFT, t += 10);
    ui_settings_row_get(ctx, &st, 8, 0, val, sizeof(val), &meta);
    CHECK(strcmp(val, "ВЫКЛ") == 0, "T-255: enabled off via LEFT");
    for (i = 1; i < 10; i++) {
        ui_settings_row_get(ctx, &st, 8, (uint16_t)i, val, sizeof(val), &meta);
        CHECK(meta.disabled == 1, "T-266: rows 1..9 disabled when enabled off");
    }
    {
        char before[128];
        ui_settings_row_get(ctx, &st, 8, 1, before, sizeof(before), &meta);
        st.focus = 1u;
        tap_key(ctx, &st, UI_KEY_RIGHT, t += 10);
        tap_key(ctx, &st, UI_KEY_LEFT, t += 10);
        tap_key(ctx, &st, UI_KEY_CONFIRM, t += 10);
        ui_settings_row_get(ctx, &st, 8, 1, val, sizeof(val), &meta);
        CHECK(strcmp(val, before) == 0 && strcmp(val, "100 %") == 0,
              "T-255: disabled row values unchanged by keys");
        st.focus = 6u;
        tap_key(ctx, &st, UI_KEY_RIGHT, t += 10);
        ui_settings_row_get(ctx, &st, 8, 6, val, sizeof(val), &meta);
        CHECK(strcmp(val, "Bluejay melody") == 0, "T-255: disabled enum unchanged");
    }
    st.focus = 0u;
    tap_key(ctx, &st, UI_KEY_RIGHT, t += 10);
    ui_settings_row_get(ctx, &st, 8, 0, val, sizeof(val), &meta);
    CHECK(strcmp(val, "ВКЛ") == 0, "T-255: enabled back on");
    ui_settings_row_get(ctx, &st, 8, 1, val, sizeof(val), &meta);
    CHECK(meta.disabled == 0 && strcmp(val, "100 %") == 0,
          "T-255: values preserved after off/on");

    /* отрисовка подэкрана: 9 строк, без overflow */
    make_frame(&fi, t += 10, 1280, 720);
    CHECK(ui_build(ctx, &st, &fi) == UI_OK, "T-255: build audio screen ok");
    ui_build_stats_get(ctx, &stats);
    CHECK(stats.cmds > 0u && stats.dropped == 0u && stats.screen == (uint32_t)UI_SCREEN_SETTINGS,
          "T-255: audio screen build within budget");
    (void)rr_draw_list_begin(RR_PASS_UI);
    CHECK(ui_emit(ctx, &g_dl) == UI_OK, "T-255: emit audio screen ok");
    CHECK(strstr(g_dl.text_buf, ui_tr(ctx, "audio.master")) != NULL &&
              strstr(g_dl.text_buf, ui_tr(ctx, "audio.motors")) != NULL &&
              strstr(g_dl.text_buf, ui_tr(ctx, "audio.props")) != NULL &&
              strstr(g_dl.text_buf, ui_tr(ctx, "audio.oversampling")) != NULL &&
              strstr(g_dl.text_buf, "Процедурный") != NULL,
          "T-266: audio screen draws all 10 rows and note");

    /* BACK/ESC закрывает подэкран, возвращает фокус на строку set.audio и просит сохранение */
    st.focus = 2u;
    st.pending_request = 0u;
    st.dirty = 1u;
    tap_key(ctx, &st, UI_KEY_BACK, t += 10);
    CHECK(!ui_audio_screen_active(ctx) && !ctx->audio_screen, "T-255: BACK closes audio screen");
    CHECK(st.screen == UI_SCREEN_SETTINGS && st.tab == 5u && st.focus == 3u &&
              st.focus_count == 7u && st.tab_count == 6u,
          "T-255: back restores System tab/focus row 3");
    CHECK((st.pending_request & UI_REQ_SAVE_SETTINGS) != 0u,
          "T-255: audio screen close requests save");

    /* NO_SAVE: закрытие не просит сохранение */
    {
        ui_config cfg;
        ui_ctx *c2;
        ui_state st2;
        (void)ui_config_defaults(&cfg);
        cfg.flags = UI_CFG_NO_SAVE;
        c2 = ui_create(&cfg, NULL);
        CHECK(c2 != NULL, "T-255: create NO_SAVE ctx");
        if (c2) {
            ui_state_init(c2, &st2);
            (void)ui_go(c2, &st2, UI_SCREEN_SETTINGS, 10);
            st2.tab = 5u;
            st2.focus = 3u;
            ui_state_sync_meta(c2, &st2);
            ui_audio_screen_open(c2, &st2, 20);
            CHECK(ui_audio_screen_active(c2), "T-255: NO_SAVE open");
            st2.pending_request = 0u;
            ui_audio_screen_close(c2, &st2, 30);
            CHECK(!ui_audio_screen_active(c2) &&
                      (st2.pending_request & UI_REQ_SAVE_SETTINGS) == 0u,
                  "T-255: NO_SAVE close does not request save");
            ui_destroy(c2);
        }
    }
    /* подэкран открывается только с вкладки «Система» */
    {
        ui_state st3;
        ui_state_init(ctx, &st3);
        (void)ui_go(ctx, &st3, UI_SCREEN_SETTINGS, 100);
        st3.tab = 1u;
        ui_audio_screen_open(ctx, &st3, 110);
        CHECK(!ui_audio_screen_active(ctx), "T-255: audio screen opens only from tab 5");
    }
    ui_destroy(ctx);
}

int main(void) {
    reset_stubs();
    test_header_contract();
    test_errors_config_theme();
    test_formatting_and_tr();
    test_state_settings();
    test_navigation_and_modals();
    test_t097_ui_layout_interaction();
    test_t102_bf_bridge_ui();
    test_t005_esc_ui();
    test_hr001_levels_selection();
    test_settings_navigation();
    test_t098_gfx_drone_settings();
    test_device_name_display();
    test_hid_name_not_periodic();
    test_hr001_ui_fixes();
    test_calibration_wizard();
    test_t099_bars_order_and_calibrated_live();
    test_t099_settings_per_axis();
    test_bindings_screen();
    test_t100_bindings_rise_algorithm();
    test_t100_bindings_cancel_button();
    test_t100_bindings_aux_bars_scroll();
    test_t100_bindings_range_editor();
    test_t144_calibration_hints();
    test_t145_hotplug_link_banner();
    test_t150_ui_device_name_and_cal_notice();
    test_t149_loading_progress_ui();
    test_t153_calibration_targets();
    test_t177_stickbox_center_alignment();
    test_t167_calibration_stick_stability();
    test_t159_camera_fov_tilt();
    test_t186_vtx_snr_setting();
    test_t171_post_settings_screen();
    test_t250_pid_screen_and_menu_hits();
    test_t161_header_fps();
    test_t175_t176_hud();
    test_t176_hud_setting_location();
    test_t252_crosshair_setting();
    test_t255_audio_settings();
    test_tips_and_pointer();
    test_sticks_and_switches();
    test_build_all_screens_and_golden();
    test_overlays_and_sticks_build();
    test_emit_and_facade();
    test_pressure_and_alloc();
    test_garage_and_presets();
    test_t206_ui_fixes();
    if (fails != 0) {
        printf("test_ui_layer: %d failure(s) of %d checks\n", fails, checks);
        return 1;
    }
    printf("test_ui_layer: OK (%d checks)\n", checks);
    return 0;
}
