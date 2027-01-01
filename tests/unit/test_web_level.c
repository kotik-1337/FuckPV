/* test_web_level.c — T-229: unit/smoke-проверки web-точки входа и загрузки .mtlvl.
 *
 * Покрывает: контракт ошибок (пусто/NULL/слишком большой/повреждённый), загрузку
 * реальных уровней race_ring/bando/bando_v2 через mt_web_level_submit() (тот же
 * путь, что использует JS-мост fetch -> HEAPU8), информацию об уровне, выгрузку/повтор.
 */
#include "mt_web.h"
#include "mt_api/mt_api.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_checks;
static int g_fails;

static void check(int cond, const char *msg) {
    g_checks++;
    if (!cond) {
        g_fails++;
        fprintf(stderr, "FAIL: %s\n", msg);
    }
}

static unsigned char *read_file(const char *path, size_t *out_size) {
    FILE *f = fopen(path, "rb");
    long sz;
    unsigned char *buf;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    sz = ftell(f);
    if (sz <= 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    buf = (unsigned char *)malloc((size_t)sz);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *out_size = (size_t)sz;
    return buf;
}

static void test_level_file(const char *path, int expect_tris_min, const char *label) {
    size_t size = 0;
    unsigned char *data = read_file(path, &size);
    mt_web_info info;
    int rc;
    char msg[256];
    char name[64];

    snprintf(msg, sizeof(msg), "%s: файл прочитан", label);
    check(data != NULL && size > 0, msg);
    if (!data) return;

    memset(&info, 0, sizeof(info));
    rc = mt_web_level_submit(data, size);
    snprintf(msg, sizeof(msg), "%s: submit rc=%d (ожидается 0), size=%zu", label, rc, size);
    check(rc == MT_WEB_OK, msg);
    check(mt_web_level_loaded() == 1, "уровень помечен загруженным");
    check(mt_web_level_image_bytes() == (uint32_t)size, "image_bytes == размер файла");
    check(mt_web_level_tri_count() >= (uint32_t)expect_tris_min, "tri_count >= минимума");
    check(mt_web_level_vertex_count() > 0u, "vertex_count > 0");
    check(mt_web_level_content_hash() != 0u, "content_hash != 0");
    check(mt_web_level_id() != 0u, "level_id != 0");

    memset(&info, 0, sizeof(info));
    info.struct_size = (uint32_t)sizeof(info);
    rc = mt_web_level_get_info(&info);
    snprintf(msg, sizeof(msg), "%s: get_info rc=%d", label, rc);
    check(rc == MT_WEB_OK, msg);
    check(info.loaded == 1u, "info.loaded == 1");
    check(info.tri_count == mt_web_level_tri_count(), "info.tri_count согласован");
    check(info.content_hash == mt_web_level_content_hash(), "info.content_hash согласован");
    check(info.name[0] != '\0', "info.name непустой");

    memset(name, 0, sizeof(name));
    check(mt_web_level_name(name, sizeof(name)) > 0 && name[0] != '\0',
          "mt_web_level_name вернул имя");

    /* Повторная загрузка тем же буфером: без утечки/ошибки, тот же хеш. */
    {
        uint64_t h1 = mt_web_level_content_hash();
        rc = mt_web_level_submit(data, size);
        check(rc == MT_WEB_OK, "повторный submit rc=0");
        check(mt_web_level_content_hash() == h1, "повторный submit: тот же content_hash");
    }

    mt_web_level_unload();
    check(mt_web_level_loaded() == 0, "после unload: не загружен");
    check(mt_web_level_get_info(&info) == MT_WEB_ERR_STATE, "get_info после unload: STATE");
    free(data);
}

int main(int argc, char **argv) {
    static const unsigned char corrupt[] = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07};
    mt_web_info info;

    check(mt_web_init() == MT_WEB_OK, "mt_web_init rc=0");
    check(mt_web_abi_version() == MT_WEB_ABI_VERSION, "abi_version == MT_WEB_ABI_VERSION");
    check(mt_web_api_version() == MT_API_VERSION, "api_version == MT_API_VERSION");
    check(mt_web_fc_abi() >= 1, "fc_abi >= 1 (Betaflight backend связан)");
    check(mt_web_max_level_bytes() == MT_WEB_MAX_LEVEL_BYTES, "max_level_bytes == лимит");
    check(MT_WEB_MAX_LEVEL_BYTES == (64u * 1024u * 1024u), "лимит уровня 64 МиБ");

    check(mt_web_level_loaded() == 0, "старт: уровень не загружен");
    check(mt_web_level_submit(NULL, 10) == MT_WEB_ERR_INVALID, "NULL -> INVALID");
    check(mt_web_level_submit(corrupt, 0) == MT_WEB_ERR_INVALID, "size 0 -> INVALID");
    check(mt_web_level_submit(corrupt, MT_WEB_MAX_LEVEL_BYTES + 1u) == MT_WEB_ERR_TOO_LARGE,
          "size > лимит -> TOO_LARGE (без чтения памяти)");
    check(mt_web_level_submit(corrupt, sizeof(corrupt)) == MT_WEB_ERR_FORMAT,
          "повреждённый .mtlvl -> FORMAT");
    check(mt_web_level_loaded() == 0, "после ошибок уровень не загружен");

    memset(&info, 0, sizeof(info));
    check(mt_web_level_get_info(NULL) == MT_WEB_ERR_INVALID, "get_info(NULL) -> INVALID");
    check(mt_web_level_get_info(&info) == MT_WEB_ERR_INVALID, "get_info(struct_size=0) -> INVALID");
    info.struct_size = (uint32_t)sizeof(info);
    check(mt_web_level_get_info(&info) == MT_WEB_ERR_STATE, "get_info пустого -> STATE");

    if (argc > 1) {
        test_level_file(argv[1], 100, "race_ring");
    } else {
        check(0, "передан путь race_ring.mtlvl");
    }
    if (argc > 2) {
        test_level_file(argv[2], 100, "bando");
    } else {
        check(0, "передан путь bando.mtlvl");
    }
    if (argc > 3) {
        test_level_file(argv[3], 1000, "bando_v2");
    } else {
        check(0, "передан путь bando_v2.mtlvl");
    }

    mt_web_shutdown();
    check(mt_web_level_loaded() == 0, "shutdown: уровень выгружен");

    printf("test_web_level: checks=%d failures=%d\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}
