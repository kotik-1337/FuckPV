/* mt_web_main.c — T-229: точка входа браузерной WASM-версии FuckPV.
 * Runtime остаётся живым (JS вызывает экспортированный C ABI mt_web_*);
 * фоновая обработка/рендер подключаются в T-231.
 */
#include "mt_web.h"

int main(void) {
    mt_web_init();
    return 0;
}
