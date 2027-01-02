/* SPDX-License-Identifier: GPL-3.0-or-later */
/* fc_sitl_events.h — T-006-esc_simulation_bluejay: приватный мост событий
 * Betaflight SITL для приложения (desktop mt_app и web mt_web_runtime):
 *   - очередь фронтов FC-бипера: {virtual_time_us, on, freq_hz, mode};
 *   - очередь DShot-команд BF по моторам (beacon 1..5, save settings и т.п.).
 * Очереди фиксированного размера, детерминированы, в fc_state_hash и
 * sim_state_hash не входят. motor_mask команд — в контрактном порядке
 * моторов FR,RL,FL,RR. Публичный include/mt_api/fc_sitl.h не меняется. */
#ifndef FC_SITL_EVENTS_H
#define FC_SITL_EVENTS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct fc_sitl_beeper_event_s {
    uint32_t time_us;
    uint16_t freq_hz;
    uint8_t on;   /* 1 = on, 0 = off */
    uint8_t mode; /* beeperMode_e (BF) */
} fc_sitl_beeper_event;

/* 1 — событие записано, 0 — очередь пуста. */
int fc_sitl_beeper_pop(fc_sitl_beeper_event *out);
const char *fc_sitl_beeper_mode_name(uint8_t mode);
uint32_t fc_sitl_beeper_dropped(void);
uint32_t fc_sitl_beeper_edges_total(void);
uint32_t fc_sitl_beeper_mode_changes(void);

typedef struct fc_sitl_dshot_cmd_s {
    uint32_t time_us;
    uint8_t command;    /* 1..47 (DSHOT_CMD_*) */
    uint8_t motor_mask; /* контрактный порядок FR(0),RL(1),FL(2),RR(3) */
} fc_sitl_dshot_cmd;

/* 1 — кадр команды записан, 0 — очередь пуста. */
int fc_sitl_dshot_cmd_pop(fc_sitl_dshot_cmd *out);
uint32_t fc_sitl_dshot_cmd_dropped(void);
uint32_t fc_sitl_dshot_cmd_total(void);

#ifdef __cplusplus
}
#endif

#endif /* FC_SITL_EVENTS_H */
