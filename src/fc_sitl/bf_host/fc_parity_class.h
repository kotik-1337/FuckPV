/* SPDX-License-Identifier: GPL-3.0-or-later */
/* fc_parity_class.h — T-191: явный выбор класса дрона 3"/5"/7" для профиля
 * управления полётом ADR-040 (приватный заголовок, не входит в include/mt_api).
 *
 * Класс передаётся между приложением и FC через существующее публичное поле
 * fc_config.board.craft_name (без изменения публичного ABI v3): приложение
 * формирует каноническое имя "FuckPV 3in"/"FuckPV 5in"/"FuckPV 7in" по
 * геометрии пресета (диаметр пропеллера), а Betaflight-бэкенд
 * выбирает таблицу профиля класса. Любое иное/пустое имя трактуется
 * как baseline 5" (текущий профиль ADR-040), поэтому default-паритет и
 * golden-хеши не меняются.
 *
 * Значения per-class (T-191) — детерминированная базовая раскладка механизма;
 * финальные PID/rates/фильтры подбираются в T-195 по логам. 5" профиль —
 * ровно прежний fc_parity_default()/bf_host_parity_default().
 *
 * // thread: any; // deterministic: yes; // owns: nothing
 */
#ifndef FC_SITL_FC_PARITY_CLASS_H
#define FC_SITL_FC_PARITY_CLASS_H

#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Идентификаторы класса. Значения стабильны и не совпадают с "auto". */
#define FC_DRONE_CLASS_3IN 3
#define FC_DRONE_CLASS_5IN 5
#define FC_DRONE_CLASS_7IN 7
#define FC_DRONE_CLASS_7IN_RACING 8 /* T-212 round3: приватный подкласс 7" Racing */
#define FC_DRONE_CLASS_5IN_RACING 9 /* T-212 round4: приватный подкласс 5" Racing */
#define FC_DRONE_CLASS_TINYWHOOP 10 /* T-007-frames-fix: класс 75 мм tinywhoop (ФГДР) */
#define FC_DRONE_CLASS_DEFAULT FC_DRONE_CLASS_5IN

/* Канонические имена craft_name, по которым FC выбирает профиль класса. */
static inline const char *fc_parity_class_craft_name(int class_id) {
    switch (class_id) {
    case FC_DRONE_CLASS_3IN:
        return "FuckPV 3in";
    case FC_DRONE_CLASS_7IN:
        return "FuckPV 7in";
    case FC_DRONE_CLASS_7IN_RACING:
        return "FuckPV 7inR";
    case FC_DRONE_CLASS_5IN_RACING:
        return "FuckPV 5inR";
    case FC_DRONE_CLASS_TINYWHOOP:
        return "FuckPV 75mm";
    case FC_DRONE_CLASS_5IN:
    default:
        return "FuckPV 5in";
    }
}

/* Разбор craft_name: понимает канонические имена и короткие "3in"/"5in"/"7in";
 * всё остальное — baseline 5". */
static inline int fc_parity_class_from_craft_name(const char *name) {
    if (!name || name[0] == '\0')
        return FC_DRONE_CLASS_DEFAULT;
    if (strcmp(name, "FuckPV 3in") == 0 || strcmp(name, "3in") == 0 ||
        strncmp(name, "FuckPV 3in ", 11u) == 0)
        return FC_DRONE_CLASS_3IN;
    if (strcmp(name, "FuckPV 75mm") == 0 || strcmp(name, "75mm") == 0 ||
        strcmp(name, "FuckPV 75mm whoop") == 0)
        return FC_DRONE_CLASS_TINYWHOOP;
    if (strcmp(name, "FuckPV 7inR") == 0 || strcmp(name, "FuckPV 7in R") == 0)
        return FC_DRONE_CLASS_7IN_RACING;
    if (strcmp(name, "FuckPV 5inR") == 0 || strcmp(name, "FuckPV 5in R") == 0)
        return FC_DRONE_CLASS_5IN_RACING;
    if (strcmp(name, "FuckPV 7in") == 0 || strcmp(name, "7in") == 0 ||
        strncmp(name, "FuckPV 7in ", 11u) == 0)
        return FC_DRONE_CLASS_7IN;
    if (strcmp(name, "FuckPV 5in") == 0 || strcmp(name, "5in") == 0 ||
        strncmp(name, "FuckPV 5in ", 11u) == 0)
        return FC_DRONE_CLASS_5IN;
    return FC_DRONE_CLASS_DEFAULT;
}

/* Класс по диаметру пропеллера пресета: 75 мм (0.040 м), 3" (0.0762 м),
 * 5" (0.12954 м), 7" (0.1778 м). Пороги 0.06/0.10/0.155 м разделяют классы с
 * запасом; неизвестный диаметр — baseline 5". */
static inline int fc_parity_class_from_prop_diameter_m(float diameter_m) {
    if (!(diameter_m == diameter_m) || diameter_m <= 0.0f)
        return FC_DRONE_CLASS_DEFAULT;
    if (diameter_m < 0.060f)
        return FC_DRONE_CLASS_TINYWHOOP;
    if (diameter_m < 0.10f)
        return FC_DRONE_CLASS_3IN;
    if (diameter_m > 0.155f)
        return FC_DRONE_CLASS_7IN;
    return FC_DRONE_CLASS_5IN;
}

#ifdef __cplusplus
}
#endif

#endif /* FC_SITL_FC_PARITY_CLASS_H */
