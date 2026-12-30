/* mt_web_storage.js — T-231: браузерный storage-адаптер настроек (localStorage).
 *
 * Без npm-зависимостей; UMD (browser: window.MTWebStorage, Node: module.exports).
 * C-адаптер (src/app/app_web_storage.c) вызывает:
 *   readCString(heap, ptr) -> строка UTF-8 из памяти WASM;
 *   readCStringLen(heap, ptr, len) -> строка ровно len байт;
 *   writeCString(heap, ptr, cap, str) -> длина записанных байт или -1;
 *   getItem(key) -> строка | null; setItem(key, value) -> bool.
 * Ключи уже полные ("fuckpv.ui.v1" и т.п.). При недоступном localStorage
 * (privacy-режим/квота) используется in-memory карта и возвращается false из
 * setItem при ошибке записи; ошибки не бросаются.
 */
(function (root, factory) {
  if (typeof module === 'object' && module.exports) {
    module.exports = factory();
  } else {
    root.MTWebStorage = factory();
  }
})(typeof globalThis !== 'undefined' ? globalThis : this, function () {
  'use strict';

  var MAX_VALUE_BYTES = 65536;
  var memoryFallback = Object.create(null);
  var lastError = '';
  var backend = null;

  function detectStorage(env) {
    if (env && env.localStorage) return env.localStorage;
    try {
      if (typeof globalThis !== 'undefined' && globalThis.localStorage) {
        var probe = '__mt_probe__';
        globalThis.localStorage.setItem(probe, '1');
        globalThis.localStorage.removeItem(probe);
        return globalThis.localStorage;
      }
    } catch (e) {
      lastError = 'localStorage недоступен: ' + e;
    }
    return null;
  }

  function createStorage(env) {
    env = env || {};
    var ls = detectStorage(env);
    var mem = Object.create(null);
    var err = '';

    function readCString(heap, ptr) {
      if (!heap || !ptr || ptr < 0) return '';
      var end = ptr;
      var limit = heap.length;
      while (end < limit && heap[end] !== 0) end++;
      return utf8Decode(heap, ptr, end - ptr);
    }

    function readCStringLen(heap, ptr, len) {
      if (!heap || !ptr || ptr < 0 || len <= 0) return '';
      var n = Math.min(len, heap.length - ptr);
      return utf8Decode(heap, ptr, n);
    }

    function writeCString(heap, ptr, cap, str) {
      if (!heap || !ptr || cap <= 1) return -1;
      var bytes = utf8Encode(String(str));
      var n = Math.min(bytes.length, cap - 1);
      for (var i = 0; i < n; i++) heap[ptr + i] = bytes[i];
      heap[ptr + n] = 0;
      return n;
    }

    function utf8Encode(str) {
      if (typeof TextEncoder !== 'undefined') return new TextEncoder().encode(str);
      var out = [];
      for (var i = 0; i < str.length; i++) {
        var c = str.charCodeAt(i);
        if (c < 0x80) out.push(c);
        else if (c < 0x800) out.push(0xC0 | (c >> 6), 0x80 | (c & 63));
        else out.push(0xE0 | (c >> 12), 0x80 | ((c >> 6) & 63), 0x80 | (c & 63));
      }
      return new Uint8Array(out);
    }

    function utf8Decode(heap, ptr, len) {
      var sub = heap.subarray(ptr, ptr + len);
      if (typeof TextDecoder !== 'undefined') {
        try { return new TextDecoder('utf-8').decode(sub); } catch (e) {}
      }
      var s = '';
      for (var i = 0; i < sub.length; i++) s += String.fromCharCode(sub[i]);
      return s;
    }

    function getItem(key) {
      if (!key || typeof key !== 'string') return null;
      if (ls) {
        try {
          var v = ls.getItem(key);
          return v === null || v === undefined ? null : String(v);
        } catch (e) { err = 'storage get: ' + e; }
      }
      return Object.prototype.hasOwnProperty.call(mem, key) ? mem[key] : null;
    }

    function setItem(key, value) {
      if (!key || typeof key !== 'string') return false;
      var s = String(value);
      if (s.length > MAX_VALUE_BYTES) {
        err = 'storage value too large';
        return false;
      }
      if (ls) {
        try {
          ls.setItem(key, s);
          return true;
        } catch (e) {
          err = 'storage set: ' + e;
          return false;
        }
      }
      mem[key] = s;
      return true;
    }

    function removeItem(key) {
      if (ls) {
        try { ls.removeItem(key); return true; } catch (e) { return false; }
      }
      delete mem[key];
      return true;
    }

    return {
      readCString: readCString,
      readCStringLen: readCStringLen,
      writeCString: writeCString,
      getItem: getItem,
      setItem: setItem,
      removeItem: removeItem,
      hasLocalStorage: function () { return !!ls; },
      lastError: function () { return err; },
      memoryFallback: mem
    };
  }

  var api = createStorage();
  api.create = createStorage;
  api.MAX_VALUE_BYTES = MAX_VALUE_BYTES;
  return api;
});
