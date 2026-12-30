/* web_bridge_test.js — T-229: Node-проверки JS-моста fetch -> HEAPU8 -> submit.
 * Без npm-зависимостей; запускается tests/tooling/test_web_bridge.py.
 */
'use strict';

const path = require('path');

const bridgePath = process.argv[2];
if (!bridgePath) {
  console.error('usage: node web_bridge_test.js <mt_web_bridge.js>');
  process.exit(2);
}
const bridge = require(path.resolve(bridgePath));

let checks = 0;
let failures = 0;
function check(cond, msg) {
  checks++;
  if (!cond) {
    failures++;
    console.error('FAIL: ' + msg);
  }
}

function makeModule(opts) {
  opts = opts || {};
  const heap = new Uint8Array(opts.heapSize || 4096);
  const mod = {
    HEAPU8: heap,
    allocated: [],
    freed: [],
    submits: [],
    submitResult: opts.submitResult !== undefined ? opts.submitResult : 0,
    maxBytes: opts.maxBytes,
    _malloc(n) {
      const ptr = opts.mallocPtr !== undefined ? opts.mallocPtr : (mod.nextPtr || 16);
      mod.nextPtr = ptr + n;
      mod.allocated.push({ ptr, n });
      return ptr;
    },
    _free(p) { mod.freed.push(p); },
    _mt_web_level_submit(ptr, len) {
      mod.submits.push({ ptr, len, first: Array.from(heap.slice(ptr, ptr + Math.min(len, 4))) });
      return mod.submitResult;
    },
    _mt_web_level_loaded() { return mod.submitResult === 0 ? 1 : 0; },
    _mt_web_level_tri_count() { return opts.tris !== undefined ? opts.tris : 1234; },
    _mt_web_level_vertex_count() { return opts.verts !== undefined ? opts.verts : 567; },
    _mt_web_level_image_bytes() { return opts.imageBytes !== undefined ? opts.imageBytes : 8; },
    _mt_web_level_id() { return 1; },
    _mt_web_level_content_hash() { return 0x1234; },
    _mt_web_init() { mod.inited = (mod.inited || 0) + 1; }
  };
  if (opts.maxBytes !== undefined) {
    mod._mt_web_max_level_bytes = function () { return opts.maxBytes; };
    if (typeof opts.maxBytes !== 'function') {
      mod._mt_web_max_level_bytes = () => opts.maxBytes;
    }
  }
  return mod;
}

function responseOk(bytes, headers) {
  return {
    ok: true,
    status: 200,
    headers: headers || new Map(),
    async arrayBuffer() { return bytes; }
  };
}

async function main() {
  check(typeof bridge.loadLevelFromUrl === 'function', 'loadLevelFromUrl экспортирован');
  check(typeof bridge.loadLevelFromBytes === 'function', 'loadLevelFromBytes экспортирован');

  // 1. Успешная загрузка через fetch: байты копируются в HEAPU8 и передаются в submit.
  {
    const mod = makeModule({ maxBytes: 1024 });
    const payload = new Uint8Array([1, 2, 3, 4, 5, 6, 7, 8]);
    const res = await bridge.loadLevelFromUrl('levels/race_ring/race_ring.mtlvl', mod, {
      fetch: async () => responseOk(payload.buffer.slice(payload.byteOffset, payload.byteOffset + payload.byteLength))
    });
    check(res.ok === true && res.code === 'ok', 'успешная загрузка ok/ok');
    check(mod.submits.length === 1, 'submit вызван один раз');
    check(mod.submits[0].len === 8, 'submit получил длину 8');
    check(mod.submits[0].first.join(',') === '1,2,3,4', 'байты скопированы в HEAPU8 по ptr');
    check(mod.freed.length === 1 && mod.freed[0] === 16, 'буфер освобождён (free)');
    check(res.tri_count === 1234 && res.vertex_count === 567, 'информация об уровне возвращена');
    check(res.url === 'levels/race_ring/race_ring.mtlvl', 'url сохранён в результате');
  }

  // 2. HTTP 404.
  {
    const mod = makeModule({ maxBytes: 1024 });
    const res = await bridge.loadLevelFromUrl('levels/missing.mtlvl', mod, {
      fetch: async () => ({ ok: false, status: 404, headers: new Map() })
    });
    check(res.ok === false && res.code === 'not-found', '404 -> not-found');
    check(mod.submits.length === 0 && mod.allocated.length === 0, '404: без malloc/submit');
  }

  // 3. HTTP 500.
  {
    const mod = makeModule({ maxBytes: 1024 });
    const res = await bridge.loadLevelFromUrl('x.mtlvl', mod, {
      fetch: async () => ({ ok: false, status: 500, headers: new Map() })
    });
    check(res.ok === false && res.code === 'http-error', '500 -> http-error');
    check(res.detail && res.detail.includes('500'), '500 отражён в detail');
  }

  // 4. Сетевая ошибка (fetch rejects).
  {
    const mod = makeModule({ maxBytes: 1024 });
    const res = await bridge.loadLevelFromUrl('x.mtlvl', mod, {
      fetch: async () => { throw new Error('offline'); }
    });
    check(res.ok === false && res.code === 'network', 'network reject -> network');
    check(res.error.includes('offline'), 'сообщение сетевой ошибки сохранено');
  }

  // 5. Слишком большой файл по размеру тела (до malloc/submit).
  {
    const mod = makeModule({ maxBytes: 4 });
    const bytes = new Uint8Array(8);
    const res = await bridge.loadLevelFromUrl('big.mtlvl', mod, {
      fetch: async () => responseOk(bytes.buffer)
    });
    check(res.ok === false && res.code === 'too-large', 'size > limit -> too-large');
    check(mod.allocated.length === 0 && mod.submits.length === 0, 'too-large: без malloc/submit');
  }

  // 6. Слишком большой файл по Content-Length (до чтения тела).
  {
    const mod = makeModule({ maxBytes: 4 });
    let bodyRead = false;
    const headers = new Map([['content-length', '100']]);
    const res = await bridge.loadLevelFromUrl('big.mtlvl', mod, {
      fetch: async () => ({
        ok: true, status: 200, headers,
        async arrayBuffer() { bodyRead = true; return new ArrayBuffer(8); }
      })
    });
    check(res.ok === false && res.code === 'too-large', 'Content-Length > limit -> too-large');
    check(bodyRead === false, 'Content-Length: тело не читается');
  }

  // 7. Повреждённый файл/ошибка загрузчика (submit возвращает FORMAT).
  {
    const mod = makeModule({ maxBytes: 1024, submitResult: -3 });
    const res = await bridge.loadLevelFromUrl('bad.mtlvl', mod, {
      fetch: async () => responseOk(new Uint8Array([9, 9, 9, 9]).buffer)
    });
    check(res.ok === false && res.code === 'corrupt' && res.rc === -3, 'rc=-3 -> corrupt');
    check(mod.freed.length === 1, 'corrupt: память освобождена');
  }

  // 8. Бюджет и нехватка памяти.
  {
    const mod = makeModule({ maxBytes: 1024, submitResult: -5 });
    const res = await bridge.loadLevelFromBytes(new Uint8Array([1, 2]), mod);
    check(res.ok === false && res.code === 'budget', 'rc=-5 -> budget');

    const mod2 = makeModule({ maxBytes: 1024, mallocPtr: 0 });
    const res2 = await bridge.loadLevelFromBytes(new Uint8Array([1, 2]), mod2);
    check(res2.ok === false && res2.code === 'oom', 'malloc=0 -> oom');
  }

  // 9. Пустой файл, невалидные байты, отсутствие API модуля/fetch.
  {
    const mod = makeModule({ maxBytes: 1024 });
    const empty = await bridge.loadLevelFromBytes(new Uint8Array(0), mod);
    check(empty.ok === false && empty.code === 'empty', 'пустой -> empty');
    const bad = await bridge.loadLevelFromBytes(12345, mod);
    check(bad.ok === false && bad.code === 'invalid', 'неизвестный тип -> invalid');
    const nomod = await bridge.loadLevelFromBytes(new Uint8Array([1]), null);
    check(nomod.ok === false && nomod.code === 'no-module', 'нет API модуля -> no-module');
    const nofetch = await bridge.loadLevelFromUrl('x', mod, { fetch: null });
    // options.fetch=null => fallback на глобальный fetch (в Node 22 есть); проверяем no-fetch через явный отказ.
    check(nofetch.ok === false || nofetch.code !== 'ok', 'недоступный URL не даёт ok');
    const noApi = await bridge.loadLevelFromUrl('x.mtlvl', { HEAPU8: null }, {});
    check(noApi.ok === false && noApi.code === 'no-module', 'неполный модуль -> no-module');
  }

  // 10. initModule и maxBytes из C-API.
  {
    const mod = makeModule({ maxBytes: 3 });
    check(bridge.initModule(mod) === true && mod.inited === 1, 'initModule вызывает _mt_web_init');
    const res = await bridge.loadLevelFromBytes(new Uint8Array([1, 2, 3, 4]), mod);
    check(res.ok === false && res.code === 'too-large', 'лимит берётся из _mt_web_max_level_bytes');
  }

  console.log('web_bridge_test: checks=' + checks + ' failures=' + failures);
  process.exit(failures === 0 ? 0 : 1);
}

main().catch((e) => {
  console.error('web_bridge_test: exception:', e);
  process.exit(1);
});
