/* ui_keys.c — keyboard/screen navigation, ui_input_key, preset labels. */
#include "ui_internal.h"

#include <string.h>

const char *ui_preset_name_key(uint32_t preset_id) {
    switch (preset_id % 3u) {
    case 0u:
        return "preset.name_3";
    case 1u:
        return "preset.name_5";
    default:
        return "preset.name_7";
    }
}

const char *ui_preset_sub_key(uint32_t preset_id) {
    switch (preset_id % 3u) {
    case 0u:
        return "preset.sub_3";
    case 1u:
        return "preset.sub_5";
    default:
        return "preset.sub_7";
    }
}

const char *ui_preset_meta_key(uint32_t preset_id) {
    switch (preset_id % 3u) {
    case 0u:
        return "preset.meta_3";
    case 1u:
        return "preset.meta_5";
    default:
        return "preset.meta_7";
    }
}

/* T-206: слоты пресетов — динамический список из presets/ после ui_presets_set,
 * иначе legacy 3 пресета (обратная совместимость существующих тестов). */
uint32_t ui_preset_slots(const struct ui_ctx *ctx) {
    if (!ctx || !ctx->preset_loaded)
        return 3u;
    return ctx->preset_count;
}

const char *ui_preset_display_name(const struct ui_ctx *ctx, uint32_t preset_id) {
    if (ctx && ctx->preset_loaded) {
        const ui_preset_desc *d = ui_presets_get(ctx, preset_id);
        if (d && d->name[0])
            return d->name;
        if (d && d->id[0])
            return d->id;
        return ui_tr(ctx, "preset.unknown");
    }
    return ui_tr(ctx, ui_preset_name_key(preset_id));
}

const char *ui_preset_display_sub(const struct ui_ctx *ctx, uint32_t preset_id) {
    if (ctx && ctx->preset_loaded) {
        const ui_preset_desc *d = ui_presets_get(ctx, preset_id);
        if (d && d->subtitle[0])
            return d->subtitle;
        return "";
    }
    return ui_tr(ctx, ui_preset_sub_key(preset_id));
}

const char *ui_preset_display_meta(const struct ui_ctx *ctx, uint32_t preset_id) {
    if (ctx && ctx->preset_loaded) {
        const ui_preset_desc *d = ui_presets_get(ctx, preset_id);
        if (!d)
            return "";
        if (ctx->lang == UI_LANG_EN)
            return d->meta_en[0] ? d->meta_en : d->meta_ru;
        return d->meta_ru[0] ? d->meta_ru : d->meta_en;
    }
    return ui_tr(ctx, ui_preset_meta_key(preset_id));
}

uint8_t ui_preset_tx_dbm(const struct ui_ctx *ctx, uint32_t preset_id, int *known) {
    if (known)
        *known = 0;
    if (ctx && ctx->preset_loaded) {
        const ui_preset_desc *d = ui_presets_get(ctx, preset_id);
        if (d && d->tx_power_dbm >= 23u && d->tx_power_dbm <= 30u) {
            if (known)
                *known = 1;
            return d->tx_power_dbm;
        }
        return 27u;
    }
    if (known)
        *known = 1;
    switch (preset_id % 3u) {
    case 0u:
        return 23u;
    case 1u:
        return 27u;
    default:
        return 30u;
    }
}

uint32_t ui_preset_auw_g(const struct ui_ctx *ctx, uint32_t preset_id, int *known) {
    if (known)
        *known = 0;
    if (ctx && ctx->preset_loaded) {
        const ui_preset_desc *d = ui_presets_get(ctx, preset_id);
        if (d && d->auw_g > 0u) {
            if (known)
                *known = 1;
            return d->auw_g;
        }
        return 0u;
    }
    if (known)
        *known = 1;
    switch (preset_id % 3u) {
    case 0u:
        return 275u;
    case 1u:
        return 600u;
    default:
        return 940u;
    }
}

void ui_tab_menu_labels(int menu, const char **keys, int *count) {
    static const char *set_keys[6] = {"set.tab.ui",    "set.tab.gfx",  "set.tab.input",
                                      "set.tab.drone", "set.tab.a11y", "set.tab.sys"};
    static const char *garage_keys[6] = {"garage.tab.frame", "garage.tab.motors",
                                         "garage.tab.props", "garage.tab.battery",
                                         "garage.tab.esc",   "garage.tab.camera"};
    static const char *result_keys[3] = {"results.tab.overview", "results.tab.laps",
                                         "results.tab.graph"};
    static const char *rec_keys[3] = {"rec.filter.all", "rec.filter.race", "rec.filter.free"};
    const char **src = NULL;
    int n = 0;
    if (menu == 0) {
        src = set_keys;
        n = 6;
    } else if (menu == 1) {
        src = garage_keys;
        n = 6;
    } else if (menu == 2) {
        src = result_keys;
        n = 3;
    } else if (menu == 3) {
        src = rec_keys;
        n = 3;
    }
    if (keys && src) {
        for (int i = 0; i < n; i++)
            keys[i] = src[i];
    }
    if (count)
        *count = n;
}

static void ui_tab_cycle(ui_ctx *ctx, ui_state *st, int delta, mt_tick_t tick) {
    int n = (int)st->tab_count;
    int t;
    if (n <= 0)
        return;
    t = (int)st->tab + delta;
    while (t < 0)
        t += n;
    while (t >= n)
        t -= n;
    ui_tab_set(ctx, st, (uint8_t)t, tick);
}

static void ui_return_prev(ui_ctx *ctx, ui_state *st, mt_tick_t tick, ui_screen fallback) {
    ui_screen target = st->prev_screen;
    if (target == st->screen || (int)target < 0 || (int)target >= (int)UI_SCREEN_COUNT)
        target = fallback;
    (void)ui_go(ctx, st, target, tick);
}

static void ui_activate_row(ui_ctx *ctx, ui_state *st, mt_tick_t tick) {
    switch (st->screen) {
    case UI_SCREEN_MAIN:
        if (st->focus == 0u)
            (void)ui_go(ctx, st, UI_SCREEN_LEVELS, tick);
        else if (st->focus == 1u)
            (void)ui_go(ctx, st, UI_SCREEN_SETTINGS, tick);
        else
            (void)ui_open_modal(ctx, st, UI_MODAL_CONFIRM_QUIT_APP, tick);
        break;
    case UI_SCREEN_LEVELS:
        if (ui_preset_slots(ctx) == 0u)
            break;
        st->level_id = st->focus;
        if (st->preset_cursor >= ui_preset_slots(ctx))
            st->preset_cursor = ui_preset_slots(ctx) - 1u;
        st->drone_preset_id = st->preset_cursor;
        ui_request(ctx, st, UI_REQ_LOAD_LEVEL | UI_REQ_START_FLIGHT, tick);
        ui_emit_event(ctx, UI_EVT_START_FLIGHT, st->level_id, st->drone_preset_id, tick);
        ctx->boot_active = 1u;
        ctx->boot_until_tick = tick + UI_BOOT_TICKS;
        ctx->has_result = 0u;
        (void)ui_go(ctx, st, UI_SCREEN_FLIGHT, tick);
        break;
    case UI_SCREEN_GARAGE:
        ui_request(ctx, st, UI_REQ_APPLY_PRESET, tick);
        ui_emit_event(ctx, UI_EVT_VALUE_CHANGED, 0x0201u, st->drone_preset_id, tick);
        break;
    case UI_SCREEN_PAUSE:
        if (st->focus == 0u) {
            ui_request(ctx, st, UI_REQ_RESUME_FLIGHT, tick);
            ui_emit_event(ctx, UI_EVT_RESUME, 0u, 0u, tick);
            (void)ui_go(ctx, st, UI_SCREEN_FLIGHT, tick);
        } else if (st->focus == 1u) {
            mt_tick_t ft = ctx->last_flight_ticks;
            if (ft == 0u && tick > ctx->flight_start_tick)
                ft = tick - ctx->flight_start_tick;
            if (ft > 3u * MT_TICK_HZ) {
                (void)ui_open_modal(ctx, st, UI_MODAL_CONFIRM_RESTART, tick);
            } else {
                ui_request(ctx, st, UI_REQ_RESTART_FLIGHT, tick);
                ui_emit_event(ctx, UI_EVT_RESTART, 0u, st->drone_preset_id, tick);
                ctx->boot_active = 1u;
                ctx->boot_until_tick = tick + UI_BOOT_TICKS;
                (void)ui_go(ctx, st, UI_SCREEN_FLIGHT, tick);
            }
        } else if (st->focus == 2u) {
            (void)ui_go(ctx, st, UI_SCREEN_SETTINGS, tick);
        } else {
            (void)ui_open_modal(ctx, st, UI_MODAL_CONFIRM_EXIT_FLIGHT, tick);
        }
        break;
    case UI_SCREEN_SETTINGS:
        ui_settings_activate(ctx, st, st->focus, tick);
        break;
    case UI_SCREEN_CALIBRATION:
        if (st->focus == 0u)
            ui_calibration_next(ctx, st, tick);
        else if (st->focus == 1u)
            ui_calibration_advance(ctx, st, -1, tick);
        else if (st->focus == 2u)
            ui_calibration_retry(ctx, st, tick);
        else
            ui_calibration_cancel(ctx, st, tick);
        break;
    case UI_SCREEN_BINDINGS:
        if (ctx->detect_conflict) {
            ui_bindings_confirm(ctx, st, tick);
        } else if (!ctx->detect_active) {
            ui_bindings_start_detect(ctx, st, tick);
        }
        break;
    case UI_SCREEN_RESULTS:
        if (st->focus == 0u) {
            ui_request(ctx, st, UI_REQ_RESTART_FLIGHT, tick);
            ui_emit_event(ctx, UI_EVT_RESTART, 0u, st->drone_preset_id, tick);
            ctx->boot_active = 1u;
            ctx->boot_until_tick = tick + UI_BOOT_TICKS;
            ctx->has_result = 0u;
            (void)ui_go(ctx, st, UI_SCREEN_FLIGHT, tick);
        } else if (st->focus == 1u) {
            (void)ui_go(ctx, st, UI_SCREEN_LEVELS, tick);
        } else {
            (void)ui_go(ctx, st, UI_SCREEN_MAIN, tick);
        }
        break;
    case UI_SCREEN_RECORDS:
        (void)ui_go(ctx, st, UI_SCREEN_LEVELS, tick);
        break;
    default:
        break;
    }
}

ui_result ui_handle_key_press(struct ui_ctx *ctx, ui_state *st, ui_key key, uint8_t repeat,
                              uint8_t source, mt_tick_t tick) {
    (void)source;
    if (!ctx || !st)
        return UI_ERR_INVALID;
    if ((int)key <= (int)UI_KEY_NONE || (int)key >= (int)UI_KEY_COUNT)
        return UI_ERR_INVALID;
    if (key == UI_KEY_UP || key == UI_KEY_DOWN || key == UI_KEY_LEFT || key == UI_KEY_RIGHT ||
        key == UI_KEY_PAGE_UP || key == UI_KEY_PAGE_DOWN) {
        /* nav repeat allowed */
    } else if (repeat) {
        return UI_OK;
    }
    st->last_input_tick = tick;

    /* Esc closes a visible tooltip first (0 ms, no reopen until focus changes) */
    if (key == UI_KEY_BACK && ctx->tip_visible) {
        ui_tip_hide(ctx, 0u);
        ctx->tip_suppressed = 1u;
        return UI_OK;
    }

    /* T-149: реальная загрузка уровня не пропускается клавишами — ввод
     * игнорируется до завершения этапов. */
    if (ctx->load_active && st->screen == UI_SCREEN_FLIGHT)
        return UI_OK;

    /* boot overlay skip (legacy таймер без app-прогресса) */
    if (ctx->boot_active && st->screen == UI_SCREEN_FLIGHT && tick < ctx->boot_until_tick) {
        ctx->boot_active = 0u;
        ctx->boot_until_tick = tick;
        st->state_rev++;
        return UI_OK;
    }

    /* global keys */
    if (key == UI_KEY_DEBUG) {
        ctx->debug_overlay = ctx->debug_overlay ? 0u : 1u;
        st->state_rev++;
        ui_emit_event(ctx, UI_EVT_VALUE_CHANGED, 0xD001u, ctx->debug_overlay, tick);
        return UI_OK;
    }
    if (key == UI_KEY_LANG) {
        if (st->cms_active)
            return UI_OK;
        {
            ui_lang nl = (ctx->lang == UI_LANG_RU) ? UI_LANG_EN : UI_LANG_RU;
            (void)ui_set_lang(ctx, st, nl);
            ctx->settings.lang = (uint8_t)nl;
            st->dirty = 1u;
            st->flags |= UI_STATE_FLAG_DIRTY;
            st->state_rev++;
        }
        return UI_OK;
    }

    /* blocking modal */
    if (st->modal != (uint8_t)UI_MODAL_NONE && st->modal != (uint8_t)UI_MODAL_ERROR_BANNER) {
        if (key == UI_KEY_LEFT || key == UI_KEY_RIGHT || key == UI_KEY_UP || key == UI_KEY_DOWN ||
            key == UI_KEY_TAB_PREV || key == UI_KEY_TAB_NEXT) {
            uint8_t old = st->dialog_choice;
            st->dialog_choice = st->dialog_choice ? 0u : 1u;
            st->state_rev++;
            ui_emit_event(ctx, UI_EVT_FOCUS_MOVED, old, st->dialog_choice, tick);
        } else if (key == UI_KEY_CONFIRM) {
            (void)ui_close_modal(ctx, st, st->dialog_choice, tick);
        } else if (key == UI_KEY_BACK || key == UI_KEY_PAUSE) {
            (void)ui_close_modal(ctx, st, 0u, tick);
        }
        return UI_OK;
    }
    if (st->modal == (uint8_t)UI_MODAL_ERROR_BANNER) {
        if (key == UI_KEY_CONFIRM || key == UI_KEY_BACK || key == UI_KEY_PAUSE) {
            (void)ui_close_modal(ctx, st, 0u, tick);
            return UI_OK;
        }
    }
    if (ctx->ctrl_confirm) {
        (void)ui_control_confirm_key(ctx, st, key, tick);
        return UI_OK;
    }
    if (st->cms_active) {
        return UI_OK;
    }

    if (st->screen == UI_SCREEN_FLIGHT) {
        switch (key) {
        case UI_KEY_PAUSE:
        case UI_KEY_BACK:
            st->pause_reason = 0u;
            ui_request(ctx, st, UI_REQ_TOGGLE_PAUSE, tick);
            ui_emit_event(ctx, UI_EVT_PAUSE, 0u, 0u, tick);
            (void)ui_go(ctx, st, UI_SCREEN_PAUSE, tick);
            break;
        case UI_KEY_RESTART: {
            mt_tick_t ft = ctx->last_flight_ticks;
            if (ft == 0u && tick > ctx->flight_start_tick)
                ft = tick - ctx->flight_start_tick;
            if (ft > 3u * MT_TICK_HZ) {
                (void)ui_open_modal(ctx, st, UI_MODAL_CONFIRM_RESTART, tick);
            } else {
                ui_request(ctx, st, UI_REQ_QUICK_RESTART, tick);
                ui_emit_event(ctx, UI_EVT_RESTART, 1u, st->drone_preset_id, tick);
                ctx->boot_active = 1u;
                ctx->boot_until_tick = tick + UI_BOOT_TICKS;
            }
            break;
        }
        case UI_KEY_OSD_TOGGLE:
            st->flags ^= UI_STATE_FLAG_OSD_HIDDEN;
            st->state_rev++;
            ui_emit_event(ctx, UI_EVT_VALUE_CHANGED, 0x0301u,
                          (st->flags & UI_STATE_FLAG_OSD_HIDDEN) ? 1u : 0u, tick);
            break;
        default:
            break;
        }
        return UI_OK;
    }

    switch (st->screen) {
    case UI_SCREEN_MAIN:
        if (key == UI_KEY_UP)
            ui_focus_move(ctx, st, -1, tick);
        else if (key == UI_KEY_DOWN)
            ui_focus_move(ctx, st, 1, tick);
        else if (key == UI_KEY_CONFIRM || key == UI_KEY_RIGHT)
            ui_activate_row(ctx, st, tick);
        else if (key == UI_KEY_BACK)
            (void)ui_open_modal(ctx, st, UI_MODAL_CONFIRM_QUIT_APP, tick);
        break;
    case UI_SCREEN_LEVELS:
        if (key == UI_KEY_UP)
            ui_focus_move(ctx, st, -1, tick);
        else if (key == UI_KEY_DOWN)
            ui_focus_move(ctx, st, 1, tick);
        else if (key == UI_KEY_LEFT || key == UI_KEY_TAB_PREV || key == UI_KEY_TAB_NEXT) {
            int delta = (key == UI_KEY_LEFT || key == UI_KEY_TAB_PREV) ? -1 : 1;
            int slots = (int)ui_preset_slots(ctx);
            if (slots > 0) {
                int n = (int)st->preset_cursor + delta;
                while (n < 0)
                    n += slots;
                while (n >= slots)
                    n -= slots;
                if (ui_preset_cursor_set(ctx, st, n, tick))
                    ui_emit_event(ctx, UI_EVT_VALUE_CHANGED, 0x2101u, st->preset_cursor, tick);
            }
        } else if (key == UI_KEY_CONFIRM || key == UI_KEY_RIGHT)
            ui_activate_row(ctx, st, tick);
        else if (key == UI_KEY_BACK)
            ui_return_prev(ctx, st, tick, UI_SCREEN_MAIN);
        else if (key == UI_KEY_PAGE_UP)
            ui_focus_page(ctx, st, -1, tick);
        else if (key == UI_KEY_PAGE_DOWN)
            ui_focus_page(ctx, st, 1, tick);
        break;
    case UI_SCREEN_GARAGE:
        if (key == UI_KEY_UP)
            ui_focus_move(ctx, st, -1, tick);
        else if (key == UI_KEY_DOWN)
            ui_focus_move(ctx, st, 1, tick);
        else if (key == UI_KEY_TAB_PREV)
            ui_tab_cycle(ctx, st, -1, tick);
        else if (key == UI_KEY_TAB_NEXT)
            ui_tab_cycle(ctx, st, 1, tick);
        else if (key == UI_KEY_LEFT || key == UI_KEY_RIGHT) {
            int slots = (int)ui_preset_slots(ctx);
            if (slots > 0) {
                int n = (int)st->preset_cursor + ((key == UI_KEY_RIGHT) ? 1 : -1);
                while (n < 0)
                    n += slots;
                while (n >= slots)
                    n -= slots;
                if (ui_preset_cursor_set(ctx, st, n, tick))
                    ui_emit_event(ctx, UI_EVT_VALUE_CHANGED, 0x0202u, st->preset_cursor, tick);
            }
        } else if (key == UI_KEY_CONFIRM)
            ui_activate_row(ctx, st, tick);
        else if (key == UI_KEY_BACK)
            ui_return_prev(ctx, st, tick, UI_SCREEN_MAIN);
        break;
    case UI_SCREEN_PAUSE:
        if (key == UI_KEY_UP)
            ui_focus_move(ctx, st, -1, tick);
        else if (key == UI_KEY_DOWN)
            ui_focus_move(ctx, st, 1, tick);
        else if (key == UI_KEY_CONFIRM || key == UI_KEY_RIGHT)
            ui_activate_row(ctx, st, tick);
        else if (key == UI_KEY_BACK || key == UI_KEY_PAUSE) {
            ui_request(ctx, st, UI_REQ_RESUME_FLIGHT, tick);
            ui_emit_event(ctx, UI_EVT_RESUME, 0u, 0u, tick);
            (void)ui_go(ctx, st, UI_SCREEN_FLIGHT, tick);
        }
        break;
    case UI_SCREEN_OSD_MENU:
        if (key == UI_KEY_BACK || key == UI_KEY_PAUSE) {
            (void)ui_go(ctx, st, UI_SCREEN_PAUSE, tick);
        } else if (key == UI_KEY_LEFT || key == UI_KEY_RIGHT) {
            ui_emit_event(ctx, UI_EVT_VALUE_CHANGED, 0x0501u, key == UI_KEY_RIGHT ? 2u : 1u, tick);
            st->state_rev++;
        }
        break;
    case UI_SCREEN_SETTINGS:
        if (ctx->esc_editor) {
            /* T-005: подэкран «ESC (Bluejay)» (BACK возвращает на вкладку «Дрон/VTX»). */
            if (key == UI_KEY_UP)
                ui_focus_move(ctx, st, -1, tick);
            else if (key == UI_KEY_DOWN)
                ui_focus_move(ctx, st, 1, tick);
            else if (key == UI_KEY_LEFT)
                ui_esc_editor_step(ctx, st, st->focus, -1, tick);
            else if (key == UI_KEY_RIGHT) {
                if (st->focus >= 1u && st->focus <= 3u)
                    ui_esc_editor_activate(ctx, st, st->focus, tick);
                else
                    ui_esc_editor_step(ctx, st, st->focus, 1, tick);
            } else if (key == UI_KEY_CONFIRM)
                ui_esc_editor_activate(ctx, st, st->focus, tick);
            else if (key == UI_KEY_PAGE_UP)
                ui_focus_page(ctx, st, -1, tick);
            else if (key == UI_KEY_PAGE_DOWN)
                ui_focus_page(ctx, st, 1, tick);
            else if (key == UI_KEY_BACK)
                ui_esc_editor_close(ctx, st, tick);
            break;
        }
        if (ctx->audio_screen) {
            /* T-255: подэкран «Звук» (BACK возвращает на вкладку «Система»). */
            if (key == UI_KEY_UP)
                ui_focus_move(ctx, st, -1, tick);
            else if (key == UI_KEY_DOWN)
                ui_focus_move(ctx, st, 1, tick);
            else if (key == UI_KEY_LEFT)
                ui_audio_step(ctx, st, st->focus, -1, tick);
            else if (key == UI_KEY_RIGHT)
                ui_audio_step(ctx, st, st->focus, 1, tick);
            else if (key == UI_KEY_CONFIRM)
                ui_audio_activate(ctx, st, st->focus, tick);
            else if (key == UI_KEY_PAGE_UP)
                ui_focus_page(ctx, st, -1, tick);
            else if (key == UI_KEY_PAGE_DOWN)
                ui_focus_page(ctx, st, 1, tick);
            else if (key == UI_KEY_BACK)
                ui_audio_screen_close(ctx, st, tick);
            break;
        }
        if (ctx->control_screen) {
            /* T-219: подэкран «Профиль управления» (BACK возвращает на «Дрон/VTX»). */
            if (key == UI_KEY_UP)
                ui_focus_move(ctx, st, -1, tick);
            else if (key == UI_KEY_DOWN)
                ui_focus_move(ctx, st, 1, tick);
            else if (key == UI_KEY_LEFT)
                ui_control_step(ctx, st, st->focus, -1, tick);
            else if (key == UI_KEY_RIGHT) {
                if (st->focus < 4u)
                    ui_control_activate(ctx, st, st->focus, tick);
                else
                    ui_control_step(ctx, st, st->focus, 1, tick);
            } else if (key == UI_KEY_CONFIRM)
                ui_control_activate(ctx, st, st->focus, tick);
            else if (key == UI_KEY_PAGE_UP)
                ui_focus_page(ctx, st, -1, tick);
            else if (key == UI_KEY_PAGE_DOWN)
                ui_focus_page(ctx, st, 1, tick);
            else if (key == UI_KEY_BACK)
                ui_control_screen_close(ctx, st, tick);
            break;
        }
        if (ctx->post_screen) {
            /* T-171: отдельный экран «Постобработка» (BACK возвращает на «Графику»). */
            if (key == UI_KEY_UP)
                ui_focus_move(ctx, st, -1, tick);
            else if (key == UI_KEY_DOWN)
                ui_focus_move(ctx, st, 1, tick);
            else if (key == UI_KEY_LEFT)
                ui_post_settings_step(ctx, st, st->focus, -1, tick);
            else if (key == UI_KEY_RIGHT)
                ui_post_settings_step(ctx, st, st->focus, 1, tick);
            else if (key == UI_KEY_CONFIRM)
                ui_post_settings_activate(ctx, st, st->focus, tick);
            else if (key == UI_KEY_PAGE_UP)
                ui_focus_page(ctx, st, -1, tick);
            else if (key == UI_KEY_PAGE_DOWN)
                ui_focus_page(ctx, st, 1, tick);
            else if (key == UI_KEY_BACK)
                ui_post_screen_close(ctx, st, tick);
            break;
        }
        if (key == UI_KEY_UP)
            ui_focus_move(ctx, st, -1, tick);
        else if (key == UI_KEY_DOWN)
            ui_focus_move(ctx, st, 1, tick);
        else if (key == UI_KEY_LEFT)
            ui_settings_step(ctx, st, st->focus, -1, tick);
        else if (key == UI_KEY_RIGHT) {
            if (ui_settings_row_is_action(ctx, st, (int)st->tab, st->focus))
                ui_settings_activate(ctx, st, st->focus, tick);
            else
                ui_settings_step(ctx, st, st->focus, 1, tick);
        } else if (key == UI_KEY_TAB_PREV)
            ui_tab_cycle(ctx, st, -1, tick);
        else if (key == UI_KEY_TAB_NEXT)
            ui_tab_cycle(ctx, st, 1, tick);
        else if (key == UI_KEY_PAGE_UP)
            ui_focus_page(ctx, st, -1, tick);
        else if (key == UI_KEY_PAGE_DOWN)
            ui_focus_page(ctx, st, 1, tick);
        else if (key == UI_KEY_CONFIRM)
            ui_settings_activate(ctx, st, st->focus, tick);
        else if (key == UI_KEY_BACK) {
            if (ctx->control.dirty && ctx->control.has_profile) {
                ui_control_confirm_begin(ctx, st, 2u, 0u, st->prev_screen, tick);
                break;
            }
            if (!(ctx->cfg.flags & UI_CFG_NO_SAVE)) {
                ui_request(ctx, st, UI_REQ_SAVE_SETTINGS, tick);
                if (ctx->cal_profile_dirty)
                    ui_request(ctx, st, UI_REQ_SAVE_HID_PROFILE, tick);
            }
            ctx->cal_profile_dirty = 0u;
            ctx->control_screen = 0u;
            st->dirty = 0u;
            st->flags &= ~UI_STATE_FLAG_DIRTY;
            st->state_rev++;
            ui_return_prev(ctx, st, tick, UI_SCREEN_MAIN);
        }
        break;
    case UI_SCREEN_CALIBRATION:
        if (ctx->cal_running && ctx->cal_step == 4u &&
            (key == UI_KEY_UP || key == UI_KEY_DOWN || key == UI_KEY_LEFT || key == UI_KEY_RIGHT)) {
            if (key == UI_KEY_UP) {
                ctx->cal_edit_row =
                    (uint8_t)((ctx->cal_edit_row + UI_CAL_EDIT_ROWS - 1u) % UI_CAL_EDIT_ROWS);
                st->state_rev++;
            } else if (key == UI_KEY_DOWN) {
                ctx->cal_edit_row = (uint8_t)((ctx->cal_edit_row + 1u) % UI_CAL_EDIT_ROWS);
                st->state_rev++;
            } else {
                ui_cal_edit_adjust(ctx, st, (int)ctx->cal_edit_row, (key == UI_KEY_RIGHT) ? 1 : -1,
                                   tick);
            }
            break;
        }
        if (key == UI_KEY_UP)
            ui_focus_move(ctx, st, -1, tick);
        else if (key == UI_KEY_DOWN)
            ui_focus_move(ctx, st, 1, tick);
        else if (key == UI_KEY_TAB_PREV)
            ui_calibration_advance(ctx, st, -1, tick);
        else if (key == UI_KEY_TAB_NEXT)
            ui_calibration_advance(ctx, st, 1, tick);
        else if (key == UI_KEY_CONFIRM || key == UI_KEY_RIGHT)
            ui_activate_row(ctx, st, tick);
        else if (key == UI_KEY_BACK)
            ui_calibration_cancel(ctx, st, tick);
        break;
    case UI_SCREEN_BINDINGS:
        if (key == UI_KEY_UP)
            ui_focus_move(ctx, st, -1, tick);
        else if (key == UI_KEY_DOWN)
            ui_focus_move(ctx, st, 1, tick);
        else if (key == UI_KEY_PAGE_UP)
            ui_scroll_action(ctx, st, UI_SCROLL_BINDINGS_AUX, -1, 1, 0u, tick);
        else if (key == UI_KEY_PAGE_DOWN)
            ui_scroll_action(ctx, st, UI_SCROLL_BINDINGS_AUX, 1, 1, 0u, tick);
        else if (key == UI_KEY_TAB_PREV || key == UI_KEY_TAB_NEXT) {
            if (!ctx->detect_active && !ctx->detect_conflict) {
                ctx->bind_edit_field ^= 1u;
                st->state_rev++;
            }
        } else if (key == UI_KEY_CONFIRM) {
            if (ctx->detect_conflict)
                ui_bindings_confirm(ctx, st, tick);
            else if (!ctx->detect_active)
                ui_bindings_start_detect(ctx, st, tick);
        } else if (key == UI_KEY_RIGHT) {
            if (ctx->detect_conflict)
                ui_bindings_confirm(ctx, st, tick);
            else if (!ctx->detect_active) {
                if (st->focus < UI_BINDING_COUNT && ctx->bindings[st->focus].set)
                    ui_bindings_adjust_range(ctx, st, (uint8_t)st->focus, (int)ctx->bind_edit_field,
                                             1, tick);
                else
                    ui_bindings_start_detect(ctx, st, tick);
            }
        } else if (key == UI_KEY_LEFT) {
            if (ctx->detect_conflict)
                ui_bindings_cancel_detect(ctx, st, tick);
            else if (!ctx->detect_active && st->focus < UI_BINDING_COUNT &&
                     ctx->bindings[st->focus].set)
                ui_bindings_adjust_range(ctx, st, (uint8_t)st->focus, (int)ctx->bind_edit_field, -1,
                                         tick);
        } else if (key == UI_KEY_DELETE)
            ui_bindings_clear(ctx, st, tick);
        else if (key == UI_KEY_BACK) {
            if (ctx->detect_active || ctx->detect_conflict || ctx->detect_timeout) {
                ui_bindings_cancel_detect(ctx, st, tick);
            } else {
                ui_return_prev(ctx, st, tick, UI_SCREEN_SETTINGS);
            }
        }
        break;
    case UI_SCREEN_RESULTS:
        if (key == UI_KEY_UP)
            ui_focus_move(ctx, st, -1, tick);
        else if (key == UI_KEY_DOWN)
            ui_focus_move(ctx, st, 1, tick);
        else if (key == UI_KEY_TAB_PREV)
            ui_tab_cycle(ctx, st, -1, tick);
        else if (key == UI_KEY_TAB_NEXT)
            ui_tab_cycle(ctx, st, 1, tick);
        else if (key == UI_KEY_CONFIRM || key == UI_KEY_RIGHT)
            ui_activate_row(ctx, st, tick);
        else if (key == UI_KEY_BACK)
            (void)ui_go(ctx, st, UI_SCREEN_MAIN, tick);
        break;
    case UI_SCREEN_RECORDS:
        if (key == UI_KEY_UP)
            ui_focus_move(ctx, st, -1, tick);
        else if (key == UI_KEY_DOWN)
            ui_focus_move(ctx, st, 1, tick);
        else if (key == UI_KEY_TAB_PREV)
            ui_tab_cycle(ctx, st, -1, tick);
        else if (key == UI_KEY_TAB_NEXT)
            ui_tab_cycle(ctx, st, 1, tick);
        else if (key == UI_KEY_CONFIRM || key == UI_KEY_RIGHT)
            (void)ui_go(ctx, st, UI_SCREEN_LEVELS, tick);
        else if (key == UI_KEY_BACK)
            (void)ui_go(ctx, st, UI_SCREEN_MAIN, tick);
        break;
    default:
        break;
    }
    (void)ui_state_sync_meta(ctx, st);
    return UI_OK;
}

ui_result ui_input_key(ui_ctx *ctx, ui_state *st, const ui_key_event *ev) {
    if (!ctx || !st || !ev)
        return UI_ERR_INVALID;
    if (ev->struct_size != (uint32_t)sizeof(ui_key_event))
        return UI_ERR_INVALID;
    if ((int)ev->key < 0 || (int)ev->key >= (int)UI_KEY_COUNT)
        return UI_ERR_INVALID;
    if (ev->source >= 4u)
        return UI_ERR_INVALID;
    if (!ev->pressed) {
        if (ev->key == UI_KEY_UP)
            ctx->nav_held[0] = 0u;
        else if (ev->key == UI_KEY_DOWN)
            ctx->nav_held[1] = 0u;
        else if (ev->key == UI_KEY_LEFT)
            ctx->nav_held[2] = 0u;
        else if (ev->key == UI_KEY_RIGHT)
            ctx->nav_held[3] = 0u;
        return UI_OK;
    }
    return ui_handle_key_press(ctx, st, ev->key, ev->repeat, ev->source, ev->tick);
}
