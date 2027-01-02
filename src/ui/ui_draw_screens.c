/* ui_draw_screens.c — MAIN/LEVELS/GARAGE/FLIGHT/PAUSE/OSD_MENU/RESULTS/RECORDS. */
#include "ui_draw_priv.h"

#include <stdio.h>
#include <string.h>

#define UI_LAYER_BG 0u
#define UI_LAYER_PANEL 10u
#define UI_LAYER_HEADER 20u
#define UI_LAYER_CONTENT 30u
#define UI_LAYER_FOCUS 40u
#define UI_LAYER_HINT 60u

static void ui_cat(char *dst, size_t cap, const char *s) {
    size_t n;
    if (!dst || cap == 0u)
        return;
    n = strlen(dst);
    while (s && *s && n + 1u < cap)
        dst[n++] = *s++;
    dst[n] = '\0';
}

static void ui_cat_int(char *dst, size_t cap, int32_t v) {
    char b[24];
    (void)ui_fmt_int(b, sizeof(b), v);
    ui_cat(dst, cap, b);
}

/* T-161: единый формат строки FPS для MAIN-заголовка и плашки FLIGHT. */
static void ui_fps_text(char *dst, size_t cap, const ui_frame_in *in) {
    if (!dst || cap == 0u)
        return;
    dst[0] = '\0';
    ui_cat_int(dst, cap, (int32_t)(in && in->perf_fps ? in->perf_fps : 60u));
    ui_cat(dst, cap, " FPS");
}

static void ui_draw_corners(ui_ctx *ctx) {
    const uint32_t c = UI_COL_LINE2;
    ui_d_hline(ctx, 50.0f, 22.0f, 12.0f, 1.0f, c, UI_LAYER_HEADER);
    ui_d_vline(ctx, 50.0f, 22.0f, 10.0f, 1.0f, c, UI_LAYER_HEADER);
    ui_d_hline(ctx, 1218.0f, 22.0f, 12.0f, 1.0f, c, UI_LAYER_HEADER);
    ui_d_vline(ctx, 1229.0f, 22.0f, 10.0f, 1.0f, c, UI_LAYER_HEADER);
    ui_d_hline(ctx, 50.0f, 697.0f, 12.0f, 1.0f, c, UI_LAYER_HEADER);
    ui_d_vline(ctx, 50.0f, 688.0f, 10.0f, 1.0f, c, UI_LAYER_HEADER);
    ui_d_hline(ctx, 1218.0f, 697.0f, 12.0f, 1.0f, c, UI_LAYER_HEADER);
    ui_d_vline(ctx, 1229.0f, 688.0f, 10.0f, 1.0f, c, UI_LAYER_HEADER);
}

static void ui_top_scan(ui_ctx *ctx) {
    ui_d_hline(ctx, 0.0f, 0.0f, 1280.0f, 2.0f, UI_COL_LINE2, UI_LAYER_BG + 1u);
    ui_d_hline(ctx, 0.0f, 2.0f, 1280.0f, 1.0f, UI_COL_LINE, UI_LAYER_BG + 1u);
}

/* T-206: значения пресета из динамического списка (или legacy fallback). */
static const char *preset_auw_str(struct ui_ctx *ctx, uint32_t id, char *buf, size_t cap) {
    int known = 0;
    uint32_t g = ui_preset_auw_g(ctx, id, &known);
    if (known && g > 0u) {
        snprintf(buf, cap, "%u g", (unsigned)g);
        return buf;
    }
    return "—";
}
static const char *preset_tw_str(struct ui_ctx *ctx, uint32_t id) {
    if (!ctx || !ctx->preset_loaded) {
        switch (id % 3u) {
        case 0u:
            return "≈5.6";
        case 1u:
            return "9.3";
        default:
            return "≈5.2";
        }
    }
    {
        const ui_preset_desc *d = ui_presets_get(ctx, id);
        if (!d)
            return "—";
        if (strcmp(d->id, "drone_3_cinewhoop") == 0)
            return "≈5.6";
        if (strcmp(d->id, "drone_5_freestyle") == 0)
            return "9.3";
        if (strcmp(d->id, "drone_7_longrange") == 0)
            return "≈5.2";
        if (strcmp(d->id, "drone_tinywhoop_75") == 0)
            return "≈4.5";
    }
    return "—";
}
static const char *preset_time_str(struct ui_ctx *ctx, uint32_t id) {
    if (!ctx || !ctx->preset_loaded) {
        switch (id % 3u) {
        case 1u:
            return "~3.0 min";
        default:
            return "—";
        }
    }
    {
        const ui_preset_desc *d = ui_presets_get(ctx, id);
        if (d && strcmp(d->id, "drone_5_freestyle") == 0)
            return "~3.0 min";
        if (d && strcmp(d->id, "drone_tinywhoop_75") == 0)
            return "~5.0 min";
    }
    return "—";
}
/* T-174/T-206: имя уровня из динамического списка с локализацией RU/EN
 * и fallback на общее name (старые уровни без локализованных полей). */
static const char *ui_level_name_lang(struct ui_ctx *ctx, uint32_t id) {
    const ui_level_desc *d = ui_levels_get(ctx, id);
    if (!d)
        return ui_tr(ctx, "levels.unknown");
    if (ctx->lang == UI_LANG_EN) {
        if (d->name_en[0])
            return d->name_en;
        if (d->name[0])
            return d->name;
    } else {
        if (d->name_ru[0])
            return d->name_ru;
        if (d->name[0])
            return d->name;
    }
    return ui_tr(ctx, "levels.unknown");
}
static const char *ui_level_name(struct ui_ctx *ctx, uint32_t id) {
    return ui_level_name_lang(ctx, id);
}
static const char *ui_level_desc_lang(struct ui_ctx *ctx, const ui_level_desc *d) {
    if (!d)
        return "";
    if (ctx->lang == UI_LANG_EN) {
        if (d->description_en[0])
            return d->description_en;
        return d->description;
    }
    if (d->description_ru[0])
        return d->description_ru;
    return d->description;
}

/* ------------------------------------------------------------------ MAIN */

void ui_d_screen_main(struct ui_ctx *ctx, const ui_state *st, const ui_frame_in *in) {
    static const char *keys[4] = {"↑↓", "Enter", "L", "F3"};
    static const char *labels[4] = {"hint.select", "hint.open", "hint.lang", "hint.stats"};
    static const char *row_keys[3] = {"menu.flight", "menu.settings", "menu.quit"};
    static const char *row_hints[3] = {"menu.fly_hint", "menu.settings_hint", "menu.quit_hint"};
    char right[64];
    float y;
    uint32_t i;
    right[0] = '\0';
    ui_cat(right, sizeof(right), "RU/EN · OSD 30×16 · F3");
    /* T-161: FPS в верхней правой части после подписи, только при show_fps. */
    if (ctx->settings.show_fps) {
        char fpsb[32];
        ui_fps_text(fpsb, sizeof(fpsb), in);
        ui_cat(right, sizeof(right), " · ");
        ui_cat(right, sizeof(right), fpsb);
    }
    ui_d_header(ctx, st, "app.title", "app.subtitle", right);
    ui_d_panel(ctx, 64.0f, 104.0f, 560.0f, 496.0f);
    ui_d_text(ctx, 92.0f, 124.0f, ui_tr(ctx, "menu.main"), 1, UI_COL_OK, UI_LAYER_CONTENT, 0);
    ui_d_text(ctx, 92.0f + ui_d_text_width_virtual(ctx, ui_tr(ctx, "menu.main"), 1) + 8.0f, 124.0f,
              "/ MAIN", 1, UI_COL_DIM, UI_LAYER_CONTENT, 0);
    for (i = 0u; i < 3u; i++) {
        char idx[4];
        idx[0] = '0';
        idx[1] = (char)('1' + i);
        idx[2] = '\0';
        y = 160.0f + (float)i * 42.0f;
        ui_d_menu_row(ctx, 92.0f, y, 504.0f, 40.0f, ui_tr(ctx, row_keys[i]),
                      ui_tr(ctx, row_hints[i]), idx, (int)(st->focus == i), 0, 0x0100u + i);
        ui_d_hit(ctx, 0x0100u + i, UI_HIT_ROW, (uint16_t)i, 0, (uint16_t)i, 92.0f, y, 504.0f,
                 40.0f);
    }
    ui_d_text_wrap(ctx, 92.0f, 486.0f, 504.0f, ui_tr(ctx, "menu.post_mvp_note"), 1, UI_COL_DIM,
                   UI_LAYER_CONTENT, 0);
    ui_d_text_wrap(ctx, 92.0f, 522.0f, 504.0f, ui_tr(ctx, "menu.note"), 1, UI_COL_DIM,
                   UI_LAYER_CONTENT, 0);

    ui_d_panel(ctx, 656.0f, 104.0f, 560.0f, 496.0f);
    ui_d_text(ctx, 684.0f, 124.0f, ui_tr(ctx, "preset.active"), 1, UI_COL_OK, UI_LAYER_CONTENT, 0);
    ui_d_text(ctx, 684.0f + ui_d_text_width_virtual(ctx, ui_tr(ctx, "preset.active"), 1) + 8.0f,
              124.0f, "/ PRESET", 1, UI_COL_DIM, UI_LAYER_CONTENT, 0);
    ui_d_text(ctx, 684.0f, 162.0f, ui_preset_display_name(ctx, st->drone_preset_id), 0,
              UI_COL_AMBER, UI_LAYER_CONTENT, 1);
    ui_d_text_clip(ctx, 684.0f, 198.0f, 500.0f, ui_preset_display_sub(ctx, st->drone_preset_id),
                   1, UI_COL_DIM, UI_LAYER_CONTENT, 0, 0u, NULL);
    ui_d_hline(ctx, 684.0f, 230.0f, 504.0f, 1.0f, UI_COL_LINE, UI_LAYER_CONTENT);
    {
        char auw_buf[24];
        ui_d_kv(ctx, 684.0f, 244.0f, 504.0f, ui_tr(ctx, "preset.auw"),
                preset_auw_str(ctx, st->drone_preset_id, auw_buf, sizeof(auw_buf)), UI_COL_HI, 0);
    }
    ui_d_kv(ctx, 684.0f, 280.0f, 504.0f, ui_tr(ctx, "preset.tw"),
            preset_tw_str(ctx, st->drone_preset_id), UI_COL_HI, 0);
    ui_d_kv(ctx, 684.0f, 316.0f, 504.0f, ui_tr(ctx, "preset.time_mix"),
            preset_time_str(ctx, st->drone_preset_id), UI_COL_HI, 0);
    ui_d_kv(ctx, 684.0f, 352.0f, 504.0f, ui_tr(ctx, "preset.level"),
            ui_level_name(ctx, st->level_id), UI_COL_HI, 0);
    ui_d_kv(ctx, 684.0f, 388.0f, 504.0f, ui_tr(ctx, "preset.input"),
            ui_tr(ctx, (st->flags & UI_STATE_FLAG_PAD_CONNECTED) ? "preset.input_hid"
                                                                 : "preset.input_keyboard"),
            (st->flags & UI_STATE_FLAG_PAD_CONNECTED) ? UI_COL_HI : UI_COL_DIM, 0);
    ui_d_kv(ctx, 684.0f, 424.0f, 504.0f, ui_tr(ctx, "preset.osd"),
            ui_tr(ctx, ctx->a11y_osd_readable ? "preset.osd_readable" : "set.osd_realistic"),
            UI_COL_OK, 0);
    ui_d_text_wrap(ctx, 684.0f, 486.0f, 504.0f, ui_tr(ctx, "preset.note"), 1, UI_COL_DIM,
                   UI_LAYER_CONTENT, 0);
    ui_d_hintbar(ctx, st, in, keys, labels, 4);
}

/* ------------------------------------------------------------------ LEVELS */

void ui_d_screen_levels(struct ui_ctx *ctx, const ui_state *st, const ui_frame_in *in) {
    static const char *keys[5] = {"↑↓", "Enter/→", "Q/E", "Esc", "L"};
    static const char *labels[5] = {"hint.select", "hint.fly", "hint.preset", "hint.back",
                                    "hint.lang"};
    uint32_t i;
    float card_h = 0.0f;
    float step;
    float note_y;
    ui_d_header(ctx, st, "levels.title", "levels.subtitle",
                st->lang == UI_LANG_EN ? "MODE: FREE FLIGHT" : "РЕЖИМ: СВОБОДНЫЙ ПОЛЁТ");
    ui_d_panel(ctx, 64.0f, 98.0f, 380.0f, 520.0f);
    ui_d_text(ctx, 92.0f, 118.0f, ui_tr(ctx, "levels.preset"), 1, UI_COL_OK, UI_LAYER_CONTENT, 0);
    ui_d_text(ctx, 92.0f + ui_d_text_width_virtual(ctx, ui_tr(ctx, "levels.preset"), 1) + 8.0f,
              118.0f, "/ PRESET", 1, UI_COL_DIM, UI_LAYER_CONTENT, 0);
    /* T-097 (PP1): no "SELECTED" plate; card height shrinks to wrapped text. */
    {
        uint32_t slots = ui_preset_slots(ctx);
        uint32_t pvis = 3u;
        uint32_t first = (uint32_t)ctx->preset_scroll;
        if (first >= slots)
            first = 0u;
        for (i = 0u; i < slots; i++) {
            int ls = ui_text_wrap_lines(ctx, ui_preset_display_sub(ctx, i), 304.0f, 1);
            int lm = ui_text_wrap_lines(ctx, ui_preset_display_meta(ctx, i), 304.0f, 1);
            float h = 46.0f + (float)(ls + lm) * 18.0f;
            if (h > card_h)
                card_h = h;
        }
        if (card_h < 72.0f)
            card_h = 72.0f;
        if (card_h > 110.0f)
            card_h = 110.0f;
        step = card_h + 12.0f;
        if (slots == 0u) {
            ui_d_text_wrap(ctx, 100.0f, 150.0f, 304.0f, ui_tr(ctx, "levels.presets_empty"), 1,
                           UI_COL_DIM, UI_LAYER_CONTENT, 0);
        }
        for (i = 0u; i < pvis && first + i < slots; i++) {
            uint32_t idx = first + i;
            float y = 150.0f + (float)i * step;
            int sel = ((uint32_t)st->preset_cursor == idx);
            int hov = ui_hit_hovered(ctx, 0x1100u + idx);
            const char *subs = ui_preset_display_sub(ctx, idx);
            const char *meta = ui_preset_display_meta(ctx, idx);
            int lm = ui_text_wrap_lines(ctx, meta, 304.0f, 1);
            float meta_y = y + card_h - 8.0f - (float)lm * 18.0f;
            ui_hit *h;
            if (sel) {
                ui_d_quad(ctx, 84.0f, y, 340.0f, card_h, UI_COL_PANEL2, UI_LAYER_CONTENT);
                ui_d_outline(ctx, 84.0f, y, 340.0f, card_h, 2.0f, UI_COL_AMBER,
                             UI_LAYER_CONTENT + 1u);
            } else if (hov) {
                ui_d_quad(ctx, 84.0f, y, 340.0f, card_h, UI_COL_BG2, UI_LAYER_CONTENT);
                ui_d_outline(ctx, 84.0f, y, 340.0f, card_h, 1.0f, UI_COL_LINE2,
                             UI_LAYER_CONTENT + 1u);
            } else {
                ui_d_outline(ctx, 84.0f, y, 340.0f, card_h, 1.0f, UI_COL_LINE, UI_LAYER_CONTENT);
            }
            ui_d_text_clip(ctx, 100.0f, y + 8.0f, 304.0f, ui_preset_display_name(ctx, idx), 0,
                           sel ? UI_COL_AMBER : UI_COL_HI, UI_LAYER_CONTENT + 1u, 1, 0u, NULL);
            ui_d_text_wrap(ctx, 100.0f, y + 34.0f, 304.0f, subs, 1, UI_COL_HI,
                           UI_LAYER_CONTENT + 1u, 0);
            ui_d_text_wrap(ctx, 100.0f, meta_y, 304.0f, meta, 1, UI_COL_DIM,
                           UI_LAYER_CONTENT + 1u, 0);
            h = ui_d_hit(ctx, 0x1100u + idx, UI_HIT_ROW, (uint16_t)idx, 1, 0u, 84.0f, y, 340.0f,
                         card_h);
            (void)h;
        }
        if (slots > pvis) {
            ui_d_scrollbar(ctx, 426.0f, 150.0f, 16.0f, 3.0f * card_h + 24.0f,
                           (uint16_t)ctx->preset_scroll, (uint16_t)pvis, (uint16_t)slots, 0x1600u,
                           UI_SCROLL_PRESETS);
        }
    }
    note_y = 150.0f + 2.0f * step + card_h + 14.0f;
    ui_d_text_wrap(ctx, 92.0f, note_y, 324.0f, ui_tr(ctx, "levels.preset_note"), 1, UI_COL_DIM,
                   UI_LAYER_CONTENT, 0);

    ui_d_panel(ctx, 460.0f, 98.0f, 756.0f, 520.0f);
    ui_d_text(ctx, 488.0f, 118.0f, ui_tr(ctx, "levels.level"), 1, UI_COL_OK, UI_LAYER_CONTENT, 0);
    ui_d_text(ctx, 488.0f + ui_d_text_width_virtual(ctx, ui_tr(ctx, "levels.level"), 1) + 8.0f,
              118.0f, "/ LEVEL", 1, UI_COL_DIM, UI_LAYER_CONTENT, 0);
    {
        uint32_t total = ui_levels_count(ctx);
        uint32_t first = (uint32_t)st->scroll;
        char cnt[48];
        if (first >= total && total > 0u)
            first = total - 1u;
        if (total == 0u) {
            ui_d_text_wrap(ctx, 506.0f, 160.0f, 660.0f, ui_tr(ctx, "levels.empty"), 1, UI_COL_DIM,
                           UI_LAYER_CONTENT, 0);
        } else {
            snprintf(cnt, sizeof(cnt), "%u/%u", (unsigned)(st->focus + 1u), (unsigned)total);
            ui_d_text_align(ctx, 1000.0f, 118.0f, 140.0f, cnt, 1, UI_COL_DIM, UI_LAYER_CONTENT, 0,
                            2);
        }
        for (i = 0u; i < 2u && first + i < total; i++) {
            uint32_t idx = first + i;
            const ui_level_desc *ld = ui_levels_get(ctx, idx);
            float y = 150.0f + (float)i * 190.0f;
            int sel = (st->focus == (uint16_t)idx);
            int hov = ui_hit_hovered(ctx, 0x1200u + idx) || ui_hit_hovered(ctx, 0x1300u + idx);
            const char *nk = ui_level_name_lang(ctx, idx);
            const char *sk = ld ? ui_level_desc_lang(ctx, ld) : "";
            int dlev = ld ? (int)ld->difficulty : 0;
            int di;
            if (sel) {
                ui_d_quad(ctx, 486.0f, y, 704.0f, 170.0f, UI_COL_PANEL2, UI_LAYER_CONTENT);
                ui_d_outline(ctx, 486.0f, y, 704.0f, 170.0f, 2.0f, UI_COL_AMBER,
                             UI_LAYER_CONTENT + 1u);
            } else if (hov) {
                ui_d_quad(ctx, 486.0f, y, 704.0f, 170.0f, UI_COL_BG2, UI_LAYER_CONTENT);
                ui_d_outline(ctx, 486.0f, y, 704.0f, 170.0f, 1.0f, UI_COL_LINE2,
                             UI_LAYER_CONTENT + 1u);
            } else {
                ui_d_outline(ctx, 486.0f, y, 704.0f, 170.0f, 1.0f, UI_COL_LINE, UI_LAYER_CONTENT);
            }
            ui_d_text_clip(ctx, 506.0f, y + 14.0f, 470.0f, nk, 0, sel ? UI_COL_AMBER : UI_COL_HI,
                           UI_LAYER_CONTENT + 1u, 1, 0u, NULL);
            ui_d_text_wrap(ctx, 506.0f, y + 50.0f, 660.0f, sk, 1, UI_COL_HI, UI_LAYER_CONTENT + 1u,
                           0);
            ui_d_text(ctx, 506.0f, y + 112.0f, ui_tr(ctx, "levels.type"), 1, UI_COL_DIM,
                      UI_LAYER_CONTENT + 1u, 0);
            ui_d_text(ctx, 506.0f + ui_d_text_width_virtual(ctx, ui_tr(ctx, "levels.type"), 1),
                      y + 112.0f,
                      (ld && ld->mode[0]) ? ld->mode : ui_tr(ctx, "app.mode_free"), 1, UI_COL_HI,
                      UI_LAYER_CONTENT + 1u, 0);
            ui_d_text(ctx, 506.0f, y + 138.0f, ui_tr(ctx, "levels.difficulty"), 1, UI_COL_DIM,
                      UI_LAYER_CONTENT + 1u, 0);
            for (di = 0; di < 3; di++) {
                ui_d_icon(ctx,
                          506.0f + (float)di * 20.0f +
                              ui_d_text_width_virtual(ctx, ui_tr(ctx, "levels.difficulty"), 1),
                          y + 136.0f, 16.0f, (di < dlev) ? 1 : 0, UI_COL_AMBER,
                          UI_LAYER_CONTENT + 1u);
            }
            if (sel) {
                /* T-206: ENTER -> FLY всегда жёлтый, ховер не меняет цвет на белый. */
                ui_d_text_align(ctx, 900.0f, y + 14.0f, 244.0f, ui_tr(ctx, "levels.fly_tag"), 1,
                                UI_COL_AMBER, UI_LAYER_CONTENT + 2u, 0, 2);
            }
            ui_d_hit(ctx, 0x1200u + idx, UI_HIT_ROW, (uint16_t)idx, 0, (uint16_t)idx, 486.0f, y,
                     704.0f, 170.0f);
            if (sel) {
                ui_d_hit(ctx, 0x1300u + idx, UI_HIT_ACTION, (uint16_t)idx, 0, (uint16_t)idx,
                         980.0f, y + 8.0f, 180.0f, 26.0f);
            }
        }
        if (total > 2u) {
            ui_d_scrollbar(ctx, 1192.0f, 150.0f, 18.0f, 360.0f, (uint16_t)st->scroll, 2u,
                           (uint16_t)total, 0x1400u, UI_SCROLL_LEVELS);
        }
    }
    ui_d_text_wrap(ctx, 488.0f, 560.0f, 700.0f, ui_tr(ctx, "levels.note"), 1, UI_COL_DIM,
                   UI_LAYER_CONTENT, 0);
    ui_d_hintbar(ctx, st, in, keys, labels, 5);
}

/* ------------------------------------------------------------------ GARAGE */

void ui_d_screen_garage(struct ui_ctx *ctx, const ui_state *st, const ui_frame_in *in) {
    static const char *keys[5] = {"Q/E", "↑↓", "←→", "Esc", "L"};
    static const char *labels[5] = {"hint.tab", "hint.row", "hint.value", "hint.back", "hint.lang"};
    const char *tabs[6];
    int ntab = 0, i;
    char tabtitle[64];
    ui_d_header(ctx, st, "garage.title", NULL, "POST-MVP");
    ui_tab_menu_labels(1, tabs, &ntab);
    for (i = 0; i < ntab; i++) {
        float x = 300.0f + (float)i * 112.0f;
        int on = (st->tab == (uint8_t)i);
        int hov = ui_hit_hovered(ctx, 0x2200u + (uint32_t)i);
        if (x + 104.0f > 1210.0f)
            break;
        if (on) {
            ui_d_quad(ctx, x, 44.0f, 104.0f, 28.0f, UI_COL_AMBER, UI_LAYER_HEADER + 1u);
            ui_d_text_clip_align(ctx, x + 4.0f, 48.0f, 96.0f, 96.0f, ui_tr(ctx, tabs[i]), 1,
                                 UI_COL_BG, UI_LAYER_HEADER + 2u, 0, 1, 0u, NULL);
        } else {
            if (hov)
                ui_d_quad(ctx, x, 44.0f, 104.0f, 28.0f, UI_COL_BG2, UI_LAYER_HEADER);
            ui_d_outline(ctx, x, 44.0f, 104.0f, 28.0f, 1.0f, hov ? UI_COL_AMBER : UI_COL_LINE,
                         UI_LAYER_HEADER + 1u);
            ui_d_text_clip_align(ctx, x + 4.0f, 48.0f, 96.0f, 96.0f, ui_tr(ctx, tabs[i]), 1,
                                 hov ? UI_COL_HI : UI_COL_DIM, UI_LAYER_HEADER + 2u, 0, 1, 0u,
                                 NULL);
        }
        ui_d_hit(ctx, 0x2200u + (uint32_t)i, UI_HIT_TAB, 0u, (int16_t)i, 0u, x, 44.0f, 104.0f,
                 28.0f);
    }
    ui_d_tag(ctx, 64.0f, 88.0f, "POST-MVP", UI_COL_AMBER, 1, 0);
    ui_d_text(ctx, 140.0f, 90.0f, ui_tr(ctx, "garage.postmvp_note"), 1, UI_COL_AMBER,
              UI_LAYER_CONTENT, 0);

    ui_d_panel(ctx, 64.0f, 124.0f, 720.0f, 498.0f);
    tabtitle[0] = '\0';
    ui_cat(tabtitle, sizeof(tabtitle), ui_tr(ctx, tabs[st->tab < 6u ? st->tab : 0u]));
    ui_cat(tabtitle, sizeof(tabtitle), " / TAB");
    ui_d_text(ctx, 92.0f, 142.0f, tabtitle, 1, UI_COL_OK, UI_LAYER_CONTENT, 0);
    {
        static const char *rows5[3] = {"Apex 5\" True X", "2306 1750KV 12N14P", "Gemfan 51466 V2"};
        static const char *rows3[3] = {"Cinelog30 Frame", "1404 4600KV 12N14P", "3×2.5×3 Cine"};
        static const char *rows7[3] = {"Long-Range 7\"", "2807 1300KV 12N14P", "7×4×3 LR"};
        const char **lists = (st->drone_preset_id % 3u == 0u)   ? rows3
                             : (st->drone_preset_id % 3u == 1u) ? rows5
                                                                : rows7;
        for (i = 0; i < 3; i++) {
            float y = 184.0f + (float)i * 54.0f;
            int sel = ((int)st->focus == i);
            int hov = ui_hit_hovered(ctx, 0x2300u + (uint32_t)i);
            if (sel) {
                ui_d_quad(ctx, 88.0f, y, 672.0f, 44.0f, UI_COL_AMBER, UI_LAYER_CONTENT);
                ui_d_text_clip(ctx, 102.0f, y + 11.0f, 500.0f, lists[i], 0, UI_COL_BG,
                               UI_LAYER_CONTENT + 1u, 0, 0u, NULL);
                ui_d_text_align(ctx, 88.0f, y + 13.0f, 660.0f, "POST-MVP", 1, UI_COL_BG,
                                UI_LAYER_CONTENT + 1u, 0, 2);
            } else if (hov) {
                ui_d_quad(ctx, 88.0f, y, 672.0f, 44.0f, UI_COL_BG2, UI_LAYER_CONTENT);
                ui_d_outline(ctx, 88.0f, y, 672.0f, 44.0f, 1.0f, UI_COL_LINE2,
                             UI_LAYER_CONTENT + 1u);
                ui_d_text_clip(ctx, 102.0f, y + 11.0f, 500.0f, lists[i], 0, UI_COL_HI,
                               UI_LAYER_CONTENT + 1u, 0, 0u, NULL);
            } else {
                ui_d_text_clip(ctx, 102.0f, y + 11.0f, 500.0f, lists[i], 0, UI_COL_HI,
                               UI_LAYER_CONTENT + 1u, 0, 0u, NULL);
                ui_d_outline(ctx, 88.0f, y, 672.0f, 44.0f, 1.0f, UI_COL_LINE,
                             UI_LAYER_CONTENT + 1u);
            }
            ui_d_hit(ctx, 0x2300u + (uint32_t)i, UI_HIT_ROW, (uint16_t)i, 0, (uint16_t)i, 88.0f, y,
                     672.0f, 44.0f);
        }
    }
    ui_d_note_box(ctx, 92.0f, 372.0f, 664.0f, ui_tr(ctx, "garage.summary_note"),
                  ui_tr(ctx, "garage.postmvp_note"));

    ui_d_panel(ctx, 800.0f, 124.0f, 416.0f, 498.0f);
    ui_d_text(ctx, 824.0f, 142.0f, ui_tr(ctx, "garage.summary"), 1, UI_COL_OK, UI_LAYER_CONTENT, 0);
    ui_d_text(ctx, 824.0f + ui_d_text_width_virtual(ctx, ui_tr(ctx, "garage.summary"), 1) + 8.0f,
              142.0f, "/ SUMMARY", 1, UI_COL_DIM, UI_LAYER_CONTENT, 0);
    {
        char auw_buf[24];
        ui_d_kv(ctx, 824.0f, 186.0f, 368.0f, ui_tr(ctx, "garage.auw"),
                preset_auw_str(ctx, st->drone_preset_id, auw_buf, sizeof(auw_buf)), UI_COL_HI, 0);
    }
    ui_d_kv(ctx, 824.0f, 224.0f, 368.0f, ui_tr(ctx, "garage.tw"),
            preset_tw_str(ctx, st->drone_preset_id), UI_COL_HI, 0);
    ui_d_kv(ctx, 824.0f, 262.0f, 368.0f, ui_tr(ctx, "garage.hover"),
            (!ctx->preset_loaded && st->drone_preset_id % 3u == 1u) ? "29.8 %" : "—", UI_COL_HI, 0);
    ui_d_kv(ctx, 824.0f, 300.0f, 368.0f, ui_tr(ctx, "garage.peak_current"),
            (!ctx->preset_loaded && st->drone_preset_id % 3u == 1u) ? "130 A" : "—", UI_COL_HI, 0);
    ui_d_kv(ctx, 824.0f, 338.0f, 368.0f, ui_tr(ctx, "garage.flight_hover"),
            (!ctx->preset_loaded && st->drone_preset_id % 3u == 1u) ? "8.8 min" : "—", UI_COL_HI, 0);
    ui_d_kv(ctx, 824.0f, 376.0f, 368.0f, ui_tr(ctx, "garage.flight_mixed"),
            preset_time_str(ctx, st->drone_preset_id), UI_COL_HI, 0);
    ui_d_kv(ctx, 824.0f, 414.0f, 368.0f, ui_tr(ctx, "garage.disk"),
            (!ctx->preset_loaded && st->drone_preset_id % 3u == 1u) ? "1.01 g/cm²" : "—", UI_COL_HI, 0);
    ui_d_kv(ctx, 824.0f, 452.0f, 368.0f, ui_tr(ctx, "garage.status"), ui_tr(ctx, "garage.can_fly"),
            UI_COL_OK, 0);
    ui_d_text_wrap(ctx, 824.0f, 506.0f, 368.0f, ui_tr(ctx, "garage.postmvp_note"), 1, UI_COL_DIM,
                   UI_LAYER_CONTENT, 0);
    ui_d_hintbar(ctx, st, in, keys, labels, 5);
}

/* ------------------------------------------------------------------ stickbox */

/* T-097 (8k): stick box has no captions/status, no left-side ticks and no
 * arm/disarm colour change; the look is fixed. T-153: frame drawing is shared
 * with the calibration screen (target squares instead of the live dot).
 * T-177: all stickbox shapes are drawn in physical pixels around one common
 * integer pixel center with even sizes, so the cross, center square, dot and
 * calibration targets share the exact geometric center of the stickbox at
 * every resolution and HUD scale (no 0.5/1 px rounding shift). */
void ui_d_stickbox_frame_geom(ui_ctx *ctx, const ui_stickbox_geom *g) {
    float left = g->cx - g->box * 0.5f;
    float top = g->cy - g->box * 0.5f;
    float len = g->box - 2.0f * g->inset;
    float t = ui_d_px_even(ctx, 2.0f);
    float cs = ui_d_px_even(ctx, 12.0f * g->u);
    if (len < 2.0f)
        len = 2.0f;
    ui_d_outline_px(ctx, left, top, g->box, g->box, ui_d_px_len(ctx, 2.0f), UI_COL_CYAN,
                    UI_LAYER_CONTENT);
    ui_d_quad_px(ctx, g->cx - len * 0.5f, g->cy - t * 0.5f, len, t, UI_COL_LINE, UI_LAYER_CONTENT);
    ui_d_quad_px(ctx, g->cx - t * 0.5f, g->cy - len * 0.5f, t, len, UI_COL_LINE, UI_LAYER_CONTENT);
    ui_d_outline_px(ctx, g->cx - cs * 0.5f, g->cy - cs * 0.5f, cs, cs, ui_d_px_len(ctx, 1.0f),
                    UI_COL_LINE2, UI_LAYER_CONTENT);
}

void ui_d_stickbox_frame(ui_ctx *ctx, float xv, float yv) {
    ui_stickbox_geom g;
    ui_d_stickbox_geom(ctx, xv, yv, &g);
    ui_d_stickbox_frame_geom(ctx, &g);
}

static float ui_stick_signed_round(float v) {
    if (v >= 0.0f)
        return (float)(int32_t)(v + 0.5f);
    return -(float)(int32_t)(-v + 0.5f);
}

void ui_d_stickbox(ui_ctx *ctx, float xv, float yv, float dx, float dy, int is_throttle) {
    ui_stickbox_geom g;
    float scale = (ctx && ctx->scale > 0.0f) ? ctx->scale : 1.0f;
    float offx;
    float offy;
    float dot_x;
    float dot_y;
    ui_d_stickbox_geom(ctx, xv, yv, &g);
    ui_d_stickbox_frame_geom(ctx, &g);
    /* T-153/T-177: полное отклонение (±1) ставит 8×8 индикатор с отступом 4u
     * от рамки (центр на 8u), как целевые/захваченные квадраты; нейтраль —
     * строго в геометрическом центре стикбокса. */
    offx = dx * 34.0f * g.u;
    if (is_throttle)
        offy = -(dy * 2.0f - 1.0f) * 34.0f * g.u;
    else
        offy = -dy * 34.0f * g.u;
    offx = ui_stick_signed_round(offx * scale);
    offy = ui_stick_signed_round(offy * scale);
    if (offx > g.travel)
        offx = g.travel;
    if (offx < -g.travel)
        offx = -g.travel;
    if (offy > g.travel)
        offy = g.travel;
    if (offy < -g.travel)
        offy = -g.travel;
    dot_x = g.cx + offx;
    dot_y = g.cy + offy;
    ui_d_quad_px(ctx, dot_x - g.marker * 0.5f, dot_y - g.marker * 0.5f, g.marker, g.marker,
                 UI_COL_AMBER, UI_LAYER_CONTENT + 1u);
}

/* ------------------------------------------------------------------ FLIGHT */

void ui_d_screen_flight(struct ui_ctx *ctx, const ui_state *st, const ui_frame_in *in) {
    static const char *keys[4] = {"P", "R", "O", "F3"};
    static const char *labels[4] = {"flight.pause", "flight.restart", "flight.osd", "flight.stats"};
    char b1[96], b2[96], b3[64], bcam[64];
    float lx = 0.0f, ly = 0.0f, rx = 0.0f, ry = 0.0f;
    int mode = st->stick_mode;
    int throttle_left = (mode == 0 || mode == 2) ? 1 : 0;
    uint32_t bar_bg = ui_d_col_alpha(UI_COL_HUDPLATE, 0x72);
    uint32_t bar_line = ui_d_col_alpha(UI_COL_LINE, 0x70);
    uint32_t bar_hi = ui_d_col_alpha(UI_COL_HI, 0xd8);
    uint32_t bar_cyan = ui_d_col_alpha(UI_COL_CYAN, 0xd0);
    if (!ctx->gfx.hud) {
        /* T-176: HUD в полёте выключен — скрывается ВЕСЬ HUD: верхняя и
         * нижняя плашки, стики, углы и подсказки. Статистика F3 рисуется
         * отдельно в ui_d_draw_frame (ui_d_debug) и остаётся доступной. */
        return;
    }
    ui_top_scan(ctx);
    ui_draw_corners(ctx);
    /* T-114/T-175: HUD scale (75/100/125 %) масштабирует верхнюю/нижнюю
     * плашки и индикаторы стиков; геометрия ограничена экраном (16 px
     * поля), чтобы на 125 % плашка и текст не уходили за границы. При 100 %
     * геометрия совпадает с исходной. */
    {
        float hs = (float)(ctx->gfx.hud_scale_pct ? ctx->gfx.hud_scale_pct : 100u) / 100.0f;
        float bar_w = 1216.0f * hs;
        float bar_h = 26.0f * hs;
        float bar_x;
        float bar_y;
        float ty;
        if (bar_w > 1248.0f)
            bar_w = 1248.0f;
        if (bar_w < 320.0f)
            bar_w = 320.0f;
        bar_x = 640.0f - bar_w * 0.5f;
        bar_y = 27.0f - bar_h * 0.5f;
        if (bar_y < 8.0f)
            bar_y = 8.0f;
        ty = bar_y + 3.0f * hs;
        /* Compact translucent top strip, close to the top edge (T-085 / HR-001-05). */
        ui_d_quad(ctx, bar_x, bar_y, bar_w, bar_h, bar_bg, UI_LAYER_HEADER);
        ui_d_outline(ctx, bar_x, bar_y, bar_w, bar_h, 1.0f, bar_line, UI_LAYER_HEADER + 1u);
        ui_d_quad(ctx, bar_x + 12.0f * hs, bar_y + (bar_h - 8.0f * hs) * 0.5f, 8.0f * hs,
                  8.0f * hs, UI_COL_OK, UI_LAYER_HEADER + 1u);
        b1[0] = '\0';
        ui_cat(b1, sizeof(b1), ui_level_name(ctx, st->level_id));
        ui_cat(b1, sizeof(b1), " / ");
        ui_cat(b1, sizeof(b1), ui_preset_display_name(ctx, st->drone_preset_id));
        ui_d_text_clip(ctx, bar_x + 26.0f * hs, ty, 560.0f * hs, b1, 1, bar_hi,
                       UI_LAYER_HEADER + 1u, 0, 0u, NULL);
        b2[0] = '\0';
        ui_cat(b2, sizeof(b2), ui_tr(ctx, "flight.osd_prefix"));
        if (st->flags & UI_STATE_FLAG_OSD_HIDDEN)
            ui_cat(b2, sizeof(b2), ui_tr(ctx, "flight.osd_hidden"));
        else
            ui_cat(b2, sizeof(b2),
                   ui_tr(ctx, ctx->gfx.osd_readable ? "preset.osd_readable" : "set.osd_realistic"));
        /* T-159: FOV и угол подъёма камеры перед FPS (в зоне справа). */
        bcam[0] = '\0';
        {
            uint32_t fov = ctx->camera_fov_deg ? ctx->camera_fov_deg : (uint32_t)UI_GFX_CAM_FOV_DEFAULT;
            uint32_t tilt = ctx->camera_tilt_deg;
            ui_cat(bcam, sizeof(bcam), ui_tr(ctx, "flight.fov"));
            ui_cat(bcam, sizeof(bcam), " ");
            ui_cat_int(bcam, sizeof(bcam), (int32_t)fov);
            ui_cat(bcam, sizeof(bcam), "° · ");
            ui_cat(bcam, sizeof(bcam), ui_tr(ctx, "flight.tilt"));
            ui_cat(bcam, sizeof(bcam), " ");
            ui_cat_int(bcam, sizeof(bcam), (int32_t)tilt);
            ui_cat(bcam, sizeof(bcam), "°");
        }
        b3[0] = '\0';
        if (ctx->settings.show_fps)
            ui_fps_text(b3, sizeof(b3), in);
        {
            float fw = b3[0] ? ui_d_text_width_virtual(ctx, b3, 1) : 0.0f;
            float cw = ui_d_text_width_virtual(ctx, bcam, 1);
            if (b3[0]) {
                ui_d_text_clip_align(ctx, bar_x, ty, bar_w - 12.0f * hs, fw + 4.0f, b3, 1,
                                     ui_d_col_alpha(UI_COL_DIM, 0x90), UI_LAYER_HEADER + 1u, 0, 2,
                                     0u, NULL);
            }
            /* Камера: заканчивается левее FPS (или у правого края, если FPS скрыт). */
            {
                float cam_area_w = bar_w - 12.0f * hs - fw - (fw > 0.0f ? 14.0f : 0.0f);
                ui_d_text_clip_align(ctx, bar_x, ty, cam_area_w, cw + 4.0f, bcam, 1, bar_hi,
                                     UI_LAYER_HEADER + 1u, 0, 2, 0u, NULL);
            }
            ui_d_text_clip_align(ctx, bar_x, ty,
                                 bar_w - 12.0f * hs - fw - (fw > 0.0f ? 14.0f : 0.0f) - cw - 12.0f,
                                 180.0f, b2, 1, bar_cyan, UI_LAYER_HEADER + 1u, 0, 2, 0u, NULL);
        }
    }
    /* T-097 (8b): the OSD placeholder rectangle was removed — real OSD is
     * rendered by the FC pass; the UI no longer covers it. */
    /* sticks (8k: crosses only, no captions, no arm/disarm colour change) */
    if (st->show_stick_indicators) {
        if (ctx->hid_connected) {
            if (mode == 0) { /* Mode 2 */
                lx = ctx->hid_ch[3];
                ly = ctx->hid_ch[2];
                rx = ctx->hid_ch[0];
                ry = ctx->hid_ch[1];
            } else if (mode == 1) { /* Mode 1 */
                lx = ctx->hid_ch[3];
                ly = ctx->hid_ch[1];
                rx = ctx->hid_ch[0];
                ry = ctx->hid_ch[2];
            } else if (mode == 2) { /* Mode 3 */
                lx = ctx->hid_ch[0];
                ly = ctx->hid_ch[1];
                rx = ctx->hid_ch[3];
                ry = ctx->hid_ch[2];
            } else { /* Mode 4 */
                lx = ctx->hid_ch[0];
                ly = ctx->hid_ch[2];
                rx = ctx->hid_ch[3];
                ry = ctx->hid_ch[1];
            }
        }
        {
            float ldy = throttle_left ? (ly * 0.5f + 0.5f) : ly;
            float rdy = throttle_left ? ry : (ry * 0.5f + 0.5f);
            float hs = (float)(ctx->gfx.hud_scale_pct ? ctx->gfx.hud_scale_pct : 100u) / 100.0f;
            float half = 42.0f * hs;
            ui_d_stickbox(ctx, 202.0f - half, 562.0f - half, lx, ldy, throttle_left);
            ui_d_stickbox(ctx, 1078.0f - half, 562.0f - half, rx, rdy, !throttle_left);
        }
    }
    ui_d_hintbar_flight(ctx, st, in, keys, labels, 4);
}

/* ------------------------------------------------------------------ PAUSE */

void ui_d_screen_pause(struct ui_ctx *ctx, const ui_state *st, const ui_frame_in *in) {
    static const char *keys[3] = {"↑↓", "Enter", "Esc"};
    static const char *labels[3] = {"hint.select", "hint.confirm", "hint.resume"};
    int i;
    int focus_row;
    ui_top_scan(ctx);
    ui_draw_corners(ctx);
    ui_d_panel(ctx, 390.0f, 130.0f, 500.0f, 430.0f);
    ui_d_text(ctx, 418.0f, 148.0f, ui_tr(ctx, "pause.title"), 0, UI_COL_HI, UI_LAYER_CONTENT, 1);
    ui_d_text(ctx, 418.0f + ui_d_text_width_virtual(ctx, ui_tr(ctx, "pause.title"), 0) + 10.0f,
              152.0f, "/ PAUSE", 1, UI_COL_DIM, UI_LAYER_CONTENT, 0);
    {
        char sub[128];
        sub[0] = '\0';
        ui_cat(sub, sizeof(sub), ui_level_name(ctx, st->level_id));
        ui_cat(sub, sizeof(sub), " · ");
        ui_cat(sub, sizeof(sub), ui_preset_display_name(ctx, st->drone_preset_id));
        ui_cat(sub, sizeof(sub), " · ");
        ui_cat(sub, sizeof(sub), ui_tr(ctx, "app.mode_free"));
        ui_d_text_wrap(ctx, 418.0f, 178.0f, 444.0f, sub, 1, UI_COL_DIM, UI_LAYER_CONTENT, 0);
    }
    focus_row = 0;
    for (i = 0; i < 5; i++) {
        const char *key = "pause.resume";
        const char *hint = "hint.pause";
        int disabled = 0;
        if (i == 1) {
            key = "pause.restart";
            hint = "hint.restart";
        } else if (i == 2) {
            key = "pause.settings";
            hint = "hint.open";
        } else if (i == 3) {
            key = "pause.garage";
            hint = "pause.exit_hint";
            disabled = 1;
        } else if (i == 4) {
            key = "pause.exit";
            hint = "hint.back";
        }
        ui_d_menu_row(ctx, 418.0f, 220.0f + (float)i * 42.0f, 444.0f, 40.0f, ui_tr(ctx, key),
                      ui_tr(ctx, hint), NULL, (!disabled && st->focus == (uint16_t)focus_row),
                      disabled, disabled ? 0u : (0x4100u + (uint32_t)focus_row));
        if (!disabled) {
            ui_d_hit(ctx, 0x4100u + (uint32_t)focus_row, UI_HIT_ROW, (uint16_t)focus_row, 0,
                     (uint16_t)focus_row, 418.0f, 220.0f + (float)i * 42.0f, 444.0f, 40.0f);
            focus_row++;
        }
    }
    ui_d_text_wrap(ctx, 418.0f, 486.0f, 444.0f, ui_tr(ctx, "pause.note"), 1, UI_COL_DIM,
                   UI_LAYER_CONTENT, 0);
    ui_d_hintbar(ctx, st, in, keys, labels, 3);
}

/* ------------------------------------------------------------------ OSD menu */

void ui_d_screen_osd_menu(struct ui_ctx *ctx, const ui_state *st, const ui_frame_in *in) {
    static const char *keys[2] = {"Esc", "P"};
    static const char *labels[2] = {"hint.back", "hint.pause"};
    int i;
    ui_top_scan(ctx);
    ui_draw_corners(ctx);
    ui_d_header(ctx, st, "osd.title", "osd.readonly",
                st->cms_active ? ui_tr(ctx, "osd.sticks_fc") : "30×16");
    ui_d_panel(ctx, 64.0f, 98.0f, 1152.0f, 524.0f);
    ui_d_text(ctx, 92.0f, 118.0f, ui_tr(ctx, "osd.title"), 1, UI_COL_OK, UI_LAYER_CONTENT, 0);
    ui_d_well(ctx, 100.0f, 150.0f, 1080.0f, 420.0f);
    for (i = 0; i < 16; i++) {
        ui_d_hline(ctx, 102.0f, 152.0f + (float)i * 26.0f, 1076.0f, 1.0f, UI_COL_LINE,
                   UI_LAYER_CONTENT);
    }
    {
        char b[96];
        b[0] = '\0';
        if (in && in->osd) {
            ui_cat(b, sizeof(b), "OSD 30×16 · seq ");
            ui_cat_int(b, sizeof(b), (int32_t)in->osd->seq);
            ui_cat(b, sizeof(b), " · mode ");
            ui_cat_int(b, sizeof(b), (int32_t)in->osd->mode);
            ui_cat(b, sizeof(b), " · cols ");
            ui_cat_int(b, sizeof(b), (int32_t)in->osd->cols);
            ui_cat(b, sizeof(b), " · rows ");
            ui_cat_int(b, sizeof(b), (int32_t)in->osd->rows);
        } else {
            ui_cat(b, sizeof(b), "OSD buffer: —");
        }
        ui_d_text(ctx, 120.0f, 172.0f, b, 1, UI_COL_CYAN, UI_LAYER_CONTENT + 1u, 0);
    }
    ui_d_text_align(ctx, 100.0f, 586.0f, 1080.0f, ui_tr(ctx, "osd.note"), 1, UI_COL_DIM,
                    UI_LAYER_CONTENT, 0, 1);
    ui_d_hintbar(ctx, st, in, keys, labels, 2);
}

/* ------------------------------------------------------------------ RESULTS */

void ui_d_screen_results(struct ui_ctx *ctx, const ui_state *st, const ui_frame_in *in) {
    static const char *keys[4] = {"Tab", "↑↓", "Enter", "Esc"};
    static const char *labels[4] = {"hint.tab", "hint.select", "hint.confirm", "hint.back"};
    const char *tabs[3];
    int ntabs = 0, i;
    char b1[64], b2[64];
    const ui_flight_result *r = in ? in->result : NULL;
    ui_d_header(ctx, st,
                (r && (r->flags & UI_RESULT_CRASHED)) ? "results.crashed" : "results.title", NULL,
                (st->flags & UI_STATE_FLAG_NEW_RECORD) ? ui_tr(ctx, "results.new_record") : NULL);
    ui_tab_menu_labels(2, tabs, &ntabs);
    for (i = 0; i < ntabs; i++) {
        float x = 300.0f + (float)i * 112.0f;
        int on = (st->tab == (uint8_t)i);
        int hov = ui_hit_hovered(ctx, 0x6200u + (uint32_t)i);
        if (on) {
            ui_d_quad(ctx, x, 44.0f, 104.0f, 28.0f, UI_COL_AMBER, UI_LAYER_HEADER + 1u);
            ui_d_text_clip_align(ctx, x + 4.0f, 48.0f, 96.0f, 96.0f, ui_tr(ctx, tabs[i]), 1,
                                 UI_COL_BG, UI_LAYER_HEADER + 2u, 0, 1, 0u, NULL);
        } else {
            if (hov)
                ui_d_quad(ctx, x, 44.0f, 104.0f, 28.0f, UI_COL_BG2, UI_LAYER_HEADER);
            ui_d_outline(ctx, x, 44.0f, 104.0f, 28.0f, 1.0f, hov ? UI_COL_AMBER : UI_COL_LINE,
                         UI_LAYER_HEADER + 1u);
            ui_d_text_clip_align(ctx, x + 4.0f, 48.0f, 96.0f, 96.0f, ui_tr(ctx, tabs[i]), 1,
                                 hov ? UI_COL_HI : UI_COL_DIM, UI_LAYER_HEADER + 2u, 0, 1, 0u,
                                 NULL);
        }
        ui_d_hit(ctx, 0x6200u + (uint32_t)i, UI_HIT_TAB, 0u, (int16_t)i, 0u, x, 44.0f, 104.0f,
                 28.0f);
    }
    ui_d_panel(ctx, 64.0f, 98.0f, 756.0f, 524.0f);
    ui_d_text(ctx, 92.0f, 116.0f, ui_tr(ctx, tabs[st->tab < 3u ? st->tab : 0u]), 1, UI_COL_OK,
              UI_LAYER_CONTENT, 0);
    if (st->tab == 1u) {
        ui_d_text(ctx, 92.0f, 150.0f, ui_tr(ctx, "results.lap_col"), 1, UI_COL_DIM,
                  UI_LAYER_CONTENT, 0);
        ui_d_dotted_hline(ctx, 92.0f, 176.0f, 700.0f, UI_COL_LINE, UI_LAYER_CONTENT);
        if (in && in->lap_ticks && in->lap_count > 0u) {
            uint32_t n = in->lap_count > 12u ? 12u : in->lap_count;
            for (i = 0; i < (int)n; i++) {
                float y = 190.0f + (float)i * 28.0f;
                ui_cat_int(b1, sizeof(b1), i + 1); /* b1 reset below */
                b1[0] = '\0';
                ui_cat_int(b1, sizeof(b1), i + 1);
                ui_d_text(ctx, 92.0f, y, b1, 1, UI_COL_DIM, UI_LAYER_CONTENT, 0);
                (void)ui_fmt_time(b2, sizeof(b2), in->lap_ticks[i], 1);
                ui_d_text(ctx, 180.0f, y, b2, 0, UI_COL_HI, UI_LAYER_CONTENT, 0);
            }
            if (in->lap_count > 12u)
                ui_d_scrollbar(ctx, 780.0f, 184.0f, 16.0f, 340.0f, 0u, 12u,
                               (uint16_t)(in->lap_count > 65535u ? 65535u : in->lap_count), 0u, 0u);
        } else {
            ui_d_text(ctx, 92.0f, 200.0f, ui_tr(ctx, "results.laps"), 1, UI_COL_DIM,
                      UI_LAYER_CONTENT, 0);
        }
    } else if (st->tab == 2u) {
        if (in && in->history && in->history_count >= 2u) {
            uint32_t n = in->history_count;
            uint32_t bars = n > 64u ? 64u : n;
            uint32_t k;
            float bw = 700.0f / (float)bars;
            ui_d_outline(ctx, 100.0f, 190.0f, 700.0f, 300.0f, 1.0f, UI_COL_LINE, UI_LAYER_CONTENT);
            for (k = 0u; k < bars; k++) {
                float v = in->history[(k * (n - 1u)) / (bars > 1u ? bars - 1u : 1u)];
                float hh;
                if (!(v == v))
                    v = 0.0f;
                if (v < 0.0f)
                    v = 0.0f;
                if (v > 60.0f)
                    v = 60.0f;
                hh = v / 60.0f * 280.0f;
                if (hh < 2.0f)
                    hh = 2.0f;
                ui_d_quad(ctx, 104.0f + (float)k * bw, 486.0f - hh, bw > 2.0f ? bw - 1.0f : 1.0f,
                          hh, UI_COL_CYAN, UI_LAYER_CONTENT + 1u);
            }
        } else {
            ui_d_text(ctx, 92.0f, 200.0f, ui_tr(ctx, "results.graph_empty"), 1, UI_COL_DIM,
                      UI_LAYER_CONTENT, 0);
        }
    } else {
        static const char *k_ov[9] = {
            "results.time",      "results.best_lap",  "results.laps",
            "results.gates",     "results.crashes",   "results.distance",
            "results.max_speed", "results.avg_speed", "results.avg_throttle"};
        for (i = 0; i < 9; i++) {
            float y = 150.0f + (float)i * 34.0f;
            const char *val = "—";
            b1[0] = '\0';
            if (r) {
                switch (i) {
                case 0:
                    (void)ui_fmt_time(b1, sizeof(b1), r->flight_ticks, 1);
                    val = b1;
                    break;
                case 1:
                    if (r->best_lap_ticks) {
                        (void)ui_fmt_time(b1, sizeof(b1), r->best_lap_ticks, 1);
                        val = b1;
                    }
                    break;
                case 2:
                    ui_cat_int(b1, sizeof(b1), (int32_t)r->lap_count);
                    val = b1;
                    break;
                case 3:
                    ui_cat_int(b1, sizeof(b1), (int32_t)r->gates_passed);
                    ui_cat(b1, sizeof(b1), " / ");
                    ui_cat_int(b1, sizeof(b1), (int32_t)r->gates_total);
                    val = b1;
                    break;
                case 4:
                    ui_cat_int(b1, sizeof(b1), (int32_t)r->crash_count);
                    val = b1;
                    break;
                case 5:
                    (void)ui_fmt_fixed(b1, sizeof(b1), r->distance_m, 1);
                    ui_cat(b1, sizeof(b1), " m");
                    val = b1;
                    break;
                case 6:
                    (void)ui_fmt_speed(b1, sizeof(b1), r->max_speed_m_s,
                                       in ? in->units_aviation : 0u);
                    val = b1;
                    break;
                case 7:
                    (void)ui_fmt_speed(b1, sizeof(b1), r->avg_speed_m_s,
                                       in ? in->units_aviation : 0u);
                    val = b1;
                    break;
                case 8:
                    (void)ui_fmt_fixed(b1, sizeof(b1), r->avg_throttle_pct, 1);
                    ui_cat(b1, sizeof(b1), " %");
                    val = b1;
                    break;
                default:
                    break;
                }
            }
            ui_d_kv(ctx, 92.0f, y, 700.0f, ui_tr(ctx, k_ov[i]), val, UI_COL_HI, 0);
        }
    }
    /* action buttons */
    {
        const char *akeys[3] = {"results.repeat", "results.next", "results.to_menu"};
        for (i = 0; i < 3; i++) {
            float x = 92.0f + (float)i * 228.0f;
            ui_d_button(ctx, x, 566.0f, 216.0f, 38.0f, ui_tr(ctx, akeys[i]),
                        st->focus == (uint16_t)i, ui_hit_hovered(ctx, 0x6100u + (uint32_t)i));
            ui_d_hit(ctx, 0x6100u + (uint32_t)i, UI_HIT_BUTTON, (uint16_t)i, 0, (uint16_t)i, x,
                     566.0f, 216.0f, 38.0f);
        }
    }
    ui_d_panel(ctx, 836.0f, 98.0f, 380.0f, 524.0f);
    ui_d_text(ctx, 864.0f, 116.0f, ui_tr(ctx, "garage.summary"), 1, UI_COL_OK, UI_LAYER_CONTENT, 0);
    ui_d_kv(ctx, 864.0f, 154.0f, 324.0f, ui_tr(ctx, "results.race"),
            ui_level_name(ctx, st->level_id), UI_COL_HI, 0);
    ui_d_kv(ctx, 864.0f, 192.0f, 324.0f, ui_tr(ctx, "results.drone"),
            ui_preset_display_name(ctx, st->drone_preset_id), UI_COL_HI, 0);
    b1[0] = '\0';
    if (r) {
        (void)ui_fmt_fixed(b1, sizeof(b1), r->energy_wh, 1);
        ui_cat(b1, sizeof(b1), " Wh");
    }
    ui_d_kv(ctx, 864.0f, 230.0f, 324.0f, ui_tr(ctx, "results.energy_wh"), r ? b1 : "—", UI_COL_HI,
            0);
    b2[0] = '\0';
    if (r)
        (void)ui_fmt_fixed(b2, sizeof(b2), r->min_vbat_v, 2); /* V total */
    ui_d_kv(ctx, 864.0f, 268.0f, 324.0f, ui_tr(ctx, "results.min_cell"), r ? b2 : "—", UI_COL_HI,
            0);
    b1[0] = '\0';
    if (r) {
        (void)ui_fmt_fixed(b1, sizeof(b1), r->max_current_a, 1);
        ui_cat(b1, sizeof(b1), " A");
    }
    ui_d_kv(ctx, 864.0f, 306.0f, 324.0f, ui_tr(ctx, "results.max_current"), r ? b1 : "—", UI_COL_HI,
            0);
    b2[0] = '\0';
    if (r) {
        (void)ui_fmt_fixed(b2, sizeof(b2), r->max_esc_temp_c, 1);
        ui_cat(b2, sizeof(b2), " °C");
    }
    ui_d_kv(ctx, 864.0f, 344.0f, 324.0f, ui_tr(ctx, "results.esc_temp"), r ? b2 : "—", UI_COL_HI,
            0);
    if (in && in->record && (in->record->flags & UI_RECORD_VALID)) {
        b1[0] = '\0';
        (void)ui_fmt_time(b1, sizeof(b1), in->record->best_time_ticks, 1);
        ui_d_kv(ctx, 864.0f, 396.0f, 324.0f, ui_tr(ctx, "results.best_lap"), b1, UI_COL_AMBER, 0);
    }
    ui_d_hintbar(ctx, st, in, keys, labels, 4);
}

/* ------------------------------------------------------------------ RECORDS */

void ui_d_screen_records(struct ui_ctx *ctx, const ui_state *st, const ui_frame_in *in) {
    static const char *keys[4] = {"↑↓", "Enter", "Tab", "Esc"};
    static const char *labels[4] = {"hint.select", "hint.fly", "hint.tab", "hint.back"};
    const char *tabs[3];
    int ntabs = 0, i;
    char b1[64], b2[64];
    ui_d_header(ctx, st, "rec.title", NULL,
                st->lang == UI_LANG_EN ? "FREE FLIGHT · MVP" : "СВОБОДНЫЙ ПОЛЁТ · MVP");
    ui_tab_menu_labels(3, tabs, &ntabs);
    for (i = 0; i < ntabs; i++) {
        float x = 300.0f + (float)i * 112.0f;
        int on = (st->tab == (uint8_t)i);
        int hov = ui_hit_hovered(ctx, 0x7200u + (uint32_t)i);
        if (on) {
            ui_d_quad(ctx, x, 44.0f, 104.0f, 28.0f, UI_COL_AMBER, UI_LAYER_HEADER + 1u);
            ui_d_text_clip_align(ctx, x + 4.0f, 48.0f, 96.0f, 96.0f, ui_tr(ctx, tabs[i]), 1,
                                 UI_COL_BG, UI_LAYER_HEADER + 2u, 0, 1, 0u, NULL);
        } else {
            if (hov)
                ui_d_quad(ctx, x, 44.0f, 104.0f, 28.0f, UI_COL_BG2, UI_LAYER_HEADER);
            ui_d_outline(ctx, x, 44.0f, 104.0f, 28.0f, 1.0f, hov ? UI_COL_AMBER : UI_COL_LINE,
                         UI_LAYER_HEADER + 1u);
            ui_d_text_clip_align(ctx, x + 4.0f, 48.0f, 96.0f, 96.0f, ui_tr(ctx, tabs[i]), 1,
                                 hov ? UI_COL_HI : UI_COL_DIM, UI_LAYER_HEADER + 2u, 0, 1, 0u,
                                 NULL);
        }
        ui_d_hit(ctx, 0x7200u + (uint32_t)i, UI_HIT_TAB, 0u, (int16_t)i, 0u, x, 44.0f, 104.0f,
                 28.0f);
    }
    ui_d_panel(ctx, 64.0f, 98.0f, 1152.0f, 524.0f);
    ui_d_text(ctx, 92.0f, 118.0f, ui_tr(ctx, "rec.level"), 1, UI_COL_DIM, UI_LAYER_CONTENT, 0);
    ui_d_text(ctx, 380.0f, 118.0f, ui_tr(ctx, "rec.class"), 1, UI_COL_DIM, UI_LAYER_CONTENT, 0);
    ui_d_text(ctx, 540.0f, 118.0f, ui_tr(ctx, "rec.time"), 1, UI_COL_DIM, UI_LAYER_CONTENT, 0);
    ui_d_text(ctx, 700.0f, 118.0f, ui_tr(ctx, "rec.lap"), 1, UI_COL_DIM, UI_LAYER_CONTENT, 0);
    ui_d_text(ctx, 840.0f, 118.0f, ui_tr(ctx, "rec.speed"), 1, UI_COL_DIM, UI_LAYER_CONTENT, 0);
    ui_d_text(ctx, 1010.0f, 118.0f, ui_tr(ctx, "rec.drone"), 1, UI_COL_DIM, UI_LAYER_CONTENT, 0);
    ui_d_dotted_hline(ctx, 92.0f, 148.0f, 1096.0f, UI_COL_LINE, UI_LAYER_CONTENT);
    for (i = 0; i < 2; i++) {
        float y = 168.0f + (float)i * 64.0f;
        int sel = ((int)st->focus == i);
        const ui_record *rec = (in && in->record && (in->record->flags & UI_RECORD_VALID) &&
                                in->record->level_id == (uint32_t)i)
                                   ? in->record
                                   : NULL;
        int hov = ui_hit_hovered(ctx, 0x7100u + (uint32_t)i);
        if (sel) {
            ui_d_quad(ctx, 88.0f, y, 1104.0f, 50.0f, UI_COL_AMBER, UI_LAYER_CONTENT);
        } else if (hov) {
            ui_d_quad(ctx, 88.0f, y, 1104.0f, 50.0f, UI_COL_PANEL2, UI_LAYER_CONTENT);
            ui_d_outline(ctx, 88.0f, y, 1104.0f, 50.0f, 1.0f, UI_COL_LINE2, UI_LAYER_CONTENT);
        } else {
            ui_d_outline(ctx, 88.0f, y, 1104.0f, 50.0f, 1.0f, UI_COL_LINE, UI_LAYER_CONTENT);
        }
        {
            uint32_t fg = sel ? UI_COL_BG : UI_COL_HI;
            uint32_t dim = sel ? UI_COL_BG : UI_COL_DIM;
            ui_d_text_clip(ctx, 100.0f, y + 14.0f, 270.0f, ui_level_name(ctx, (uint32_t)i),
                           0, fg, UI_LAYER_CONTENT + 1u, 0, 0u, NULL);
            ui_d_text_clip(ctx, 380.0f, y + 16.0f, 150.0f,
                           ui_tr(ctx, i == 0 ? "rec.class_race" : "rec.class_free"), 1, dim,
                           UI_LAYER_CONTENT + 1u, 0, 0u, NULL);
            b1[0] = '\0';
            if (rec)
                (void)ui_fmt_time(b1, sizeof(b1), rec->best_time_ticks, 1);
            else
                ui_cat(b1, sizeof(b1), "—");
            ui_d_text_clip(ctx, 540.0f, y + 14.0f, 150.0f, b1, 0, fg, UI_LAYER_CONTENT + 1u, 0, 0u,
                           NULL);
            b2[0] = '\0';
            if (rec && rec->best_lap_ticks)
                (void)ui_fmt_time(b2, sizeof(b2), rec->best_lap_ticks, 1);
            else
                ui_cat(b2, sizeof(b2), "—");
            ui_d_text_clip(ctx, 700.0f, y + 14.0f, 130.0f, b2, 0, fg, UI_LAYER_CONTENT + 1u, 0, 0u,
                           NULL);
            b1[0] = '\0';
            if (rec)
                (void)ui_fmt_speed(b1, sizeof(b1), rec->top_speed_m_s,
                                   in ? in->units_aviation : 0u);
            else
                ui_cat(b1, sizeof(b1), "—");
            ui_d_text_clip(ctx, 840.0f, y + 14.0f, 160.0f, b1, 1, fg, UI_LAYER_CONTENT + 1u, 0, 0u,
                           NULL);
            ui_d_text_clip(ctx, 1010.0f, y + 16.0f, 170.0f,
                           rec && rec->drone_name[0]
                               ? rec->drone_name
                               : ui_preset_display_name(ctx, st->drone_preset_id),
                           1, dim, UI_LAYER_CONTENT + 1u, 0, 0u, NULL);
        }
        ui_d_hit(ctx, 0x7100u + (uint32_t)i, UI_HIT_ROW, (uint16_t)i, 0, (uint16_t)i, 88.0f, y,
                 1104.0f, 50.0f);
    }
    if (!(in && in->record && (in->record->flags & UI_RECORD_VALID))) {
        ui_d_text_align(ctx, 88.0f, 330.0f, 1104.0f, ui_tr(ctx, "rec.empty"), 1, UI_COL_DIM,
                        UI_LAYER_CONTENT, 0, 1);
    }
    ui_d_text_wrap(ctx, 92.0f, 552.0f, 1096.0f, ui_tr(ctx, "rec.note"), 1, UI_COL_DIM,
                   UI_LAYER_CONTENT, 0);
    ui_d_hintbar(ctx, st, in, keys, labels, 4);
}
