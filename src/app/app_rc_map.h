/* app_rc_map.h — T-250: общий паритетный путь HID-сэмпл -> RC -> FC
 * для desktop (mt_app.c) и web (mt_web_runtime.c).
 *
 * Не публичный заголовок: приватный helper модуля app. Единая реализация
 * перестановки каналов, stick_mode (Mode 2/1/3/4) и раскладки FC AETR
 * исключает расхождения desktop↔WASM. */
#ifndef APP_RC_MAP_H
#define APP_RC_MAP_H

#include "mt_api/fc_sitl.h"
#include "mt_api/platform_hid.h"

#include <string.h>

/* stick_mode: 0=Mode 2, 1=Mode 1, 2=Mode 3, 3=Mode 4 (как в UI/настройках).
 * hid_to_rc: rc_us[0]=roll, [1]=pitch, [2]=yaw, [3]=throttle. */
static inline void app_rc_apply_stick_mode(mt_rc_frame *rf, uint8_t mode) {
    uint16_t tmp;
    if (!rf)
        return;
    mode &= 3u;
    if (mode == 1u) { /* Mode 1: left pitch/yaw, right throttle/roll */
        tmp = rf->rc_us[1];
        rf->rc_us[1] = rf->rc_us[3];
        rf->rc_us[3] = tmp;
    } else if (mode == 2u) { /* Mode 3: left roll/pitch, right throttle/yaw */
        tmp = rf->rc_us[0];
        rf->rc_us[0] = rf->rc_us[2];
        rf->rc_us[2] = tmp;
        tmp = rf->rc_us[1];
        rf->rc_us[1] = rf->rc_us[3];
        rf->rc_us[3] = tmp;
    } else if (mode == 3u) { /* Mode 4: left throttle/roll, right pitch/yaw */
        tmp = rf->rc_us[0];
        rf->rc_us[0] = rf->rc_us[2];
        rf->rc_us[2] = tmp;
    }
}

/* mt_rc_frame ([Roll,Pitch,Yaw,Throttle,Aux...]) -> fc_rc_input AETR
 * ([Roll,Pitch,Throttle,Yaw,Aux...]). */
static inline void app_rc_frame_to_fc(const mt_rc_frame *in, fc_rc_input *out) {
    int i;
    if (!in || !out)
        return;
    memset(out, 0, sizeof(*out));
    out->rc_us[0] = in->rc_us[0]; /* Roll */
    out->rc_us[1] = in->rc_us[1]; /* Pitch */
    out->rc_us[2] = in->rc_us[3]; /* Throttle (Betaflight/AETR: index 2) */
    out->rc_us[3] = in->rc_us[2]; /* Yaw      (index 3) */
    for (i = 4; i < 16; i++)
        out->rc_us[i] = in->rc_us[i];
    for (i = 0; i < 16; i++)
        out->switch_state[i] = in->switch_state[i];
    out->channel_count = in->channel_count ? in->channel_count : 16u;
}

/* Полный путь полётного RC: hid_to_rc -> stick_mode -> FC AETR. */
static inline void app_rc_hid_to_fc(const mt_input_tick_sample *ts, uint8_t stick_mode,
                                    fc_rc_input *out) {
    mt_rc_frame rf;
    memset(&rf, 0, sizeof(rf));
    if (ts)
        hid_to_rc(ts, &rf);
    app_rc_apply_stick_mode(&rf, stick_mode);
    app_rc_frame_to_fc(&rf, out);
}

#endif /* APP_RC_MAP_H */
