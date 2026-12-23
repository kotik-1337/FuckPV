/* app_paths.h — T-174: переносимое разрешение runtime-путей относительно
 * каталога исполняемого файла (mt_app). Никаких абсолютных compile-time путей. */
#ifndef APP_PATHS_H
#define APP_PATHS_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Каталог исполняемого файла (без завершающего '/', кроме корня). */
int app_paths_exe_dir(char *out, size_t cap);

/* Каталог данных (по умолчанию = каталог исполняемого файла). */
int app_paths_data_dir(char *out, size_t cap);
void app_paths_set_data_dir(const char *dir);

/* Склейка dir + '/' + rel (обрабатывает пустой dir и завершающие '/').
 * Если rel абсолютный — копирует его как есть. */
int app_paths_join(char *out, size_t cap, const char *dir, const char *rel);

/* Абсолютный ли путь (Windows drive/UNC или ведущий '/' на POSIX). */
int app_paths_is_abs(const char *path);

/* Разрешить ресурс относительно data-dir: абсолютный путь — как есть;
 * относительный — data_dir/rel. */
int app_paths_resolve(char *out, size_t cap, const char *rel);

/* Для явных CLI-путей: абсолютный — как есть; относительный — сначала
 * data_dir/rel (если файл существует), иначе rel относительно cwd. */
int app_paths_resolve_existing(char *out, size_t cap, const char *rel);

/* Прародительский каталог пути (пустая строка, если разделителя нет). */
int app_paths_dirname(const char *path, char *out, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* APP_PATHS_H */
