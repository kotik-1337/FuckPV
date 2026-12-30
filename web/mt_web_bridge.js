/* mt_web_bridge.js — T-229: JS-мост загрузки .mtlvl в браузерную WASM-версию.
 *
 * Контракт (master §10.3, FILESYSTEM=0):
 *   fetch(url) -> ArrayBuffer -> HEAPU8 (malloc/free) -> _mt_web_level_submit
 *   -> существующий C-загрузчик .mtlvl (render_retro rr_level_load).
 *
 * Без npm-зависимостей; модуль UMD (browser: window.MTWeb, Node: module.exports)
 * для tooling-тестов с подменёнными fetch/Module.
 * Ошибки: 404 (not-found), HTTP (http-error), сеть (network), чтение тела
 * (read-error), слишком большой файл (too-large), пустой (empty), повреждённый
 * .mtlvl (format/corrupt), бюджет (budget), нехватка памяти (oom), отсутствие
 * API модуля (no-module/no-fetch).
 */
(function (root, factory) {
  if (typeof module === 'object' && module.exports) {
    module.exports = factory();
  } else {
    root.MTWeb = factory();
  }
})(typeof globalThis !== 'undefined' ? globalThis : this, function () {
  'use strict';

  var DEFAULT_MAX_BYTES = 64 * 1024 * 1024;
  var ABI_VERSION = 1;

  var C_OK = 0;
  var C_INVALID = -1;
  var C_TOO_LARGE = -2;
  var C_FORMAT = -3;
  var C_NOMEM = -4;
  var C_BUDGET = -5;
  var C_STATE = -6;
  var C_GL = -7;
  var C_CONFIG = -8;
  var C_STORAGE = -9;

  function codeFromC(rc) {
    switch (rc) {
      case C_OK: return 'ok';
      case C_INVALID: return 'invalid';
      case C_TOO_LARGE: return 'too-large';
      case C_FORMAT: return 'corrupt';
      case C_NOMEM: return 'oom';
      case C_BUDGET: return 'budget';
      case C_STATE: return 'state';
      case C_GL: return 'render';
      case C_CONFIG: return 'config';
      case C_STORAGE: return 'storage';
      default: return 'error';
    }
  }

  function messageFromCode(code, detail) {
    switch (code) {
      case 'ok': return 'level loaded';
      case 'not-found': return 'level not found (HTTP 404)';
      case 'http-error': return 'HTTP error ' + (detail || '');
      case 'network': return 'network error' + (detail ? ': ' + detail : '');
      case 'read-error': return 'failed to read response body' + (detail ? ': ' + detail : '');
      case 'too-large': return 'level file exceeds size limit' + (detail ? ' (' + detail + ')' : '');
      case 'empty': return 'level file is empty';
      case 'corrupt': return 'corrupt or unsupported .mtlvl';
      case 'invalid': return 'invalid argument';
      case 'budget': return 'level exceeds budget';
      case 'oom': return 'out of memory';
      case 'state': return 'invalid state';
      case 'render': return 'WebGL render error';
      case 'config': return 'configuration error';
      case 'storage': return 'browser storage error';
      case 'no-module': return 'WASM module API is not ready';
      case 'no-fetch': return 'fetch is not available';
      default: return 'load failed' + (detail ? ': ' + detail : '');
    }
  }

  function fail(code, detail, url) {
    var res = { ok: false, code: code, error: messageFromCode(code, detail) };
    if (detail !== undefined && detail !== null) res.detail = String(detail);
    if (url !== undefined && url !== null) res.url = String(url);
    return res;
  }

  function moduleMaxBytes(module, options) {
    if (options && typeof options.maxBytes === 'number' && options.maxBytes > 0) {
      return options.maxBytes;
    }
    if (module && typeof module._mt_web_max_level_bytes === 'function') {
      var m = module._mt_web_max_level_bytes();
      if (typeof m === 'number' && m > 0) return m;
    }
    return DEFAULT_MAX_BYTES;
  }

  function hasApi(module) {
    return !!module &&
      typeof module._mt_web_level_submit === 'function' &&
      typeof module._malloc === 'function' &&
      typeof module._free === 'function' &&
      !!module.HEAPU8;
  }

  function readInfo(module) {
    var info = {};
    if (typeof module._mt_web_level_loaded === 'function') info.loaded = !!module._mt_web_level_loaded();
    if (typeof module._mt_web_level_tri_count === 'function') info.tri_count = module._mt_web_level_tri_count();
    if (typeof module._mt_web_level_vertex_count === 'function') info.vertex_count = module._mt_web_level_vertex_count();
    if (typeof module._mt_web_level_image_bytes === 'function') info.image_bytes = module._mt_web_level_image_bytes();
    if (typeof module._mt_web_level_id === 'function') info.level_id = module._mt_web_level_id();
    if (typeof module._mt_web_level_content_hash === 'function') info.content_hash = module._mt_web_level_content_hash();
    return info;
  }

  function loadLevelFromBytes(bytes, module, options) {
    options = options || {};
    var url = options.url;
    if (!hasApi(module)) return fail('no-module', null, url);
    if (bytes === null || bytes === undefined) return fail('invalid', 'no bytes', url);
    var u8;
    if (typeof bytes === 'string') {
      if (typeof TextEncoder === 'undefined') return fail('invalid', 'TextEncoder missing', url);
      u8 = new TextEncoder().encode(bytes);
    } else if (bytes instanceof Uint8Array) {
      u8 = bytes;
    } else if (bytes instanceof ArrayBuffer) {
      u8 = new Uint8Array(bytes);
    } else if (ArrayBuffer.isView && ArrayBuffer.isView(bytes)) {
      u8 = new Uint8Array(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    } else {
      return fail('invalid', 'unsupported bytes type', url);
    }
    if (u8.byteLength === 0) return fail('empty', null, url);
    var limit = moduleMaxBytes(module, options);
    if (u8.byteLength > limit) {
      return fail('too-large', u8.byteLength + ' > ' + limit, url);
    }

    var ptr = module._malloc(u8.byteLength);
    if (!ptr) return fail('oom', 'malloc failed', url);
    var rc;
    try {
      module.HEAPU8.set(u8, ptr);
      rc = module._mt_web_level_submit(ptr, u8.byteLength);
    } catch (e) {
      return fail('state', String(e && e.message ? e.message : e), url);
    } finally {
      module._free(ptr);
    }
    if (rc !== C_OK) {
      var code = codeFromC(rc);
      var r = fail(code, 'rc=' + rc, url);
      r.rc = rc;
      return r;
    }
    var result = { ok: true, code: 'ok', error: messageFromCode('ok'), rc: rc, bytes: u8.byteLength };
    if (url !== undefined) result.url = String(url);
    var info = readInfo(module);
    for (var k in info) {
      if (Object.prototype.hasOwnProperty.call(info, k)) result[k] = info[k];
    }
    return result;
  }

  async function loadLevelFromUrl(url, module, options) {
    options = options || {};
    if (!hasApi(module)) return fail('no-module', null, url);
    var fetchFn = options.fetch ||
      (typeof fetch === 'function' ? fetch.bind(typeof globalThis !== 'undefined' ? globalThis : null) : null);
    if (!fetchFn) return fail('no-fetch', null, url);

    var resp;
    try {
      resp = await fetchFn(url, options.fetchOptions);
    } catch (e) {
      return fail('network', String(e && e.message ? e.message : e), url);
    }
    if (!resp) return fail('network', 'empty response', url);
    if (!resp.ok) {
      if (resp.status === 404) return fail('not-found', 'HTTP 404', url);
      return fail('http-error', 'HTTP ' + resp.status, url);
    }
    var limit = moduleMaxBytes(module, options);
    var headers = resp.headers;
    if (headers && typeof headers.get === 'function') {
      var declared = headers.get('content-length');
      if (declared !== null && declared !== undefined && declared !== '') {
        var n = parseInt(declared, 10);
        if (isFinite(n) && n > limit) {
          return fail('too-large', n + ' > ' + limit, url);
        }
      }
    }
    var ab;
    try {
      ab = await resp.arrayBuffer();
    } catch (e) {
      return fail('read-error', String(e && e.message ? e.message : e), url);
    }
    if (!ab) return fail('read-error', 'empty body', url);
    if (ab.byteLength > limit) {
      return fail('too-large', ab.byteLength + ' > ' + limit, url);
    }
    return loadLevelFromBytes(new Uint8Array(ab), module, Object.assign({}, options, { url: url }));
  }

  function initModule(module) {
    if (!hasApi(module)) return false;
    if (typeof module._mt_web_init === 'function') module._mt_web_init();
    return true;
  }

  return {
    ABI_VERSION: ABI_VERSION,
    DEFAULT_MAX_BYTES: DEFAULT_MAX_BYTES,
    loadLevelFromUrl: loadLevelFromUrl,
    loadLevelFromBytes: loadLevelFromBytes,
    initModule: initModule,
    _codeFromC: codeFromC
  };
});
