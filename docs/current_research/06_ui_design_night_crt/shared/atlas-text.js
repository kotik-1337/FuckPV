/* atlas-text.js — рендерер текста из растрового атласа IBM Plex Sans (ui_font / ui_font_small).
 * Никаких системных/TTF/CSS-шрифтов: каждый текстовый элемент [data-ru]/[data-en]/[data-text]
 * заменяется на canvas, пиксели которого копируются из атласа 256x256 R8 (1 бит/пиксель).
 * Офлайн, детерминированно, без сети. Масштаб холста — CSS transform (nearest через pixelated).
 */
(function () {
  'use strict';
  var A = window.MT_ATLAS;
  if (!A) { console.error('MT_ATLAS not loaded'); return; }
  var masks = {};
  var readyResolve;
  var readyPromise = new Promise(function (res) { readyResolve = res; });
  var lang = 'ru';
  var GLYPH = 16;
  var CELL = 16;

  function loadFont(name) {
    if (masks[name]) return Promise.resolve();
    return new Promise(function (resolve, reject) {
      var info = A.fonts[name];
      var img = new Image();
      img.onload = function () {
        try {
          var c = document.createElement('canvas');
          c.width = 256; c.height = 256;
          var x = c.getContext('2d', { willReadFrequently: true });
          x.drawImage(img, 0, 0);
          var d = x.getImageData(0, 0, 256, 256).data;
          var m = new Uint8Array(256 * 256);
          for (var i = 0; i < 256 * 256; i++) { m[i] = d[i * 4] > 127 ? 1 : 0; }
          masks[name] = m;
          resolve();
        } catch (e) { reject(e); }
      };
      img.onerror = function () { reject(new Error('atlas load failed: ' + name)); };
      img.src = info.png_data_uri;
    });
  }

  function fontInfo(small) { return A.fonts[small ? 'ui_font_small' : 'ui_font']; }

  function normCp(code) { return code === 0x00A0 ? 0x20 : code; }

  function glyph(fontName, code) {
    var info = A.fonts[fontName];
    var c = normCp(code);
    var g = info.glyphs[String(c)];
    if (!g) { g = info.glyphs['63'] || info.glyphs['32']; g = g || { cell: 0, advance: 8 }; }
    return g;
  }

  function advance(fontName, code) { return glyph(fontName, code).advance; }

  function measure(text, small) {
    var fn = small ? 'ui_font_small' : 'ui_font';
    var w = 0;
    for (var i = 0; i < text.length; i++) { w += advance(fn, text.charCodeAt(i)); }
    return w;
  }

  function maxLineWidth(lines, fontName) {
    var m = 0;
    for (var i = 0; i < lines.length; i++) {
      var w = 0;
      var s = lines[i];
      for (var j = 0; j < s.length; j++) { w += advance(fontName, s.charCodeAt(j)); }
      if (w > m) m = w;
    }
    return m;
  }

  function wrap(text, fontName, maxW) {
    var out = [];
    var paras = text.split('\n');
    for (var p = 0; p < paras.length; p++) {
      var words = paras[p].split(/ +/).filter(function (w) { return w.length > 0; });
      if (words.length === 0) { out.push(''); continue; }
      var cur = '';
      var curW = 0;
      var spaceW = advance(fontName, 32);
      for (var wi = 0; wi < words.length; wi++) {
        var word = words[wi];
        var ww = measure(word, fontName === 'ui_font_small');
        if (cur.length > 0 && curW + spaceW + ww > maxW) {
          out.push(cur); cur = ''; curW = 0;
        }
        if (ww > maxW) {
          // разбить длинное слово посимвольно
          var part = '';
          for (var ci = 0; ci < word.length; ci++) {
            var cw = advance(fontName, word.charCodeAt(ci));
            if (part.length > 0 && measure(part, fontName === 'ui_font_small') + cw > maxW) {
              out.push(part); part = ''; 
            }
            part += word[ci];
          }
          if (part.length > 0) { cur = part; curW = measure(part, fontName === 'ui_font_small'); }
        } else {
          if (cur.length === 0) { cur = word; curW = ww; }
          else { cur += ' ' + word; curW += spaceW + ww; }
        }
      }
      if (cur.length > 0) out.push(cur);
    }
    return out;
  }

  function parseColor(s) {
    var m = /rgba?\(([^)]+)\)/.exec(s || '');
    if (!m) return [255, 255, 255];
    var p = m[1].split(',').map(function (x) { return parseFloat(x); });
    return [Math.round(p[0]), Math.round(p[1]), Math.round(p[2])];
  }

  function renderElement(el) {
    var ru = el.getAttribute('data-ru');
    var en = el.getAttribute('data-en');
    var fixed = el.getAttribute('data-text');
    var text;
    if (ru !== null || en !== null) {
      text = (lang === 'en' ? (en !== null ? en : ru) : (ru !== null ? ru : en));
    } else if (fixed !== null) {
      text = fixed;
    } else {
      return;
    }
    if (text === null) text = '';
    text = String(text).replace(/&amp;/g, '&').replace(/&quot;/g, '"').replace(/&#x27;|&#39;/g, "'").replace(/&lt;/g, '<').replace(/&gt;/g, '>');
    var small = el.classList.contains('sm') || el.classList.contains('small') || el.getAttribute('data-font') === 'small';
    var fontName = small ? 'ui_font_small' : 'ui_font';
    var info = A.fonts[fontName];
    var mask = masks[fontName];
    if (!mask) return;
    var wrapW = parseInt(el.getAttribute('data-wrap') || '0', 10) || 0;
    var align = el.getAttribute('data-align') || 'left';
    var lineH = parseInt(el.getAttribute('data-lh') || '0', 10) || info.line_height;
    var bold = el.classList.contains('b') || el.hasAttribute('data-bold');
    var color = parseColor(window.getComputedStyle(el).color);
    var lines;
    var blockW;
    var blockH;
    var yOff;
    if (wrapW > 0) {
      lines = wrap(text, fontName, wrapW);
      blockW = align === 'left' ? Math.min(wrapW, Math.max(1, maxLineWidth(lines, fontName))) : wrapW;
      blockH = Math.max(1, lines.length) * lineH;
      yOff = Math.floor((lineH - GLYPH) / 2);
    } else if (text.indexOf('\n') >= 0) {
      lines = text.split('\n');
      blockW = Math.max(1, maxLineWidth(lines, fontName));
      blockH = Math.max(1, lines.length) * lineH;
      yOff = Math.floor((lineH - GLYPH) / 2);
    } else {
      lines = [text];
      blockW = Math.max(1, measure(text, small));
      blockH = GLYPH;
      yOff = 0;
    }
    var canvas = document.createElement('canvas');
    canvas.width = Math.max(1, Math.ceil(blockW) + (bold ? 1 : 0));
    canvas.height = Math.max(1, Math.ceil(blockH));
    canvas.className = 'atlas-text-canvas';
    canvas.setAttribute('aria-hidden', 'true');
    if (wrapW > 0) canvas.classList.add('block');
    var ctx = canvas.getContext('2d');
    ctx.imageSmoothingEnabled = false;
    var img = ctx.createImageData(canvas.width, canvas.height);
    var data = img.data;
    function put(x, y) {
      if (x < 0 || y < 0 || x >= canvas.width || y >= canvas.height) return;
      var idx = (y * canvas.width + x) * 4;
      data[idx] = color[0]; data[idx + 1] = color[1]; data[idx + 2] = color[2]; data[idx + 3] = 255;
    }
    for (var li = 0; li < lines.length; li++) {
      var line = lines[li];
      var lineW = measure(line, small);
      var x0 = 0;
      if (align === 'center') x0 = Math.floor((blockW - lineW) / 2);
      else if (align === 'right') x0 = blockW - lineW;
      var y0 = li * lineH + yOff;
      var cx = x0;
      for (var ci = 0; ci < line.length; ci++) {
        var g = glyph(fontName, line.charCodeAt(ci));
        var cell = g.cell;
        var sx = (cell % 16) * 16;
        var sy = Math.floor(cell / 16) * 16;
        var adv = g.advance;
        for (var gy = 0; gy < 16; gy++) {
          var my = sy + gy;
          var base = my * 256 + sx;
          for (var gx = 0; gx < 16; gx++) {
            if (mask[base + gx]) {
              put(cx + gx, y0 + gy);
              if (bold) put(cx + gx + 1, y0 + gy);
            }
          }
        }
        cx += adv;
      }
    }
    ctx.putImageData(img, 0, 0);
    el.textContent = '';
    el.appendChild(canvas);
    el.setAttribute('aria-label', text);
    el.classList.add('atlas-rendered');
  }

  function renderAll(root) {
    var scope = root || document;
    var els = scope.querySelectorAll('[data-ru],[data-en],[data-text]');
    for (var i = 0; i < els.length; i++) {
      var el = els[i];
      // не обрабатывать предков с вложенными текстовыми элементами (правило разметки)
      if (el.querySelector('[data-ru],[data-en],[data-text]')) continue;
      renderElement(el);
    }
  }

  function renderMounted() {
    var els = document.querySelectorAll('[data-ru],[data-en],[data-text]');
    for (var i = 0; i < els.length; i++) {
      var el = els[i];
      var hasData = el.hasAttribute('data-ru') || el.hasAttribute('data-en') || el.hasAttribute('data-text');
      if (!hasData && el.className && /atlas-text-canvas/.test(el.className)) continue;
      if (hasData) {
        if (el.querySelector('[data-ru],[data-en],[data-text]')) continue;
        renderElement(el);
      }
    }
    // повторно отрисовать ранее созданные canvas'ы по актуальному цвету (для смены языка/палитры)
    var canv = document.querySelectorAll('.atlas-rendered');
    for (var j = 0; j < canv.length; j++) {
      var c = canv[j];
      var hasDataC = c.hasAttribute('data-ru') || c.hasAttribute('data-en') || c.hasAttribute('data-text');
      if (hasDataC && !c.querySelector('[data-ru],[data-en],[data-text]')) renderElement(c);
    }
  }

  function setLang(l) {
    lang = (l === 'en') ? 'en' : 'ru';
    document.documentElement.setAttribute('data-lang', lang);
    document.documentElement.setAttribute('lang', lang);
    renderAll(document);
    return readyPromise.then(function () { renderAll(document); });
  }

  function init() {
    document.documentElement.setAttribute('data-lang', lang);
    var loaded = function () {
      renderAll(document);
      document.documentElement.classList.add('atlas-ready');
      readyResolve();
    };
    if (window.MTText && window.MTText._preloaded) {
      loaded();
      return;
    }
    Promise.all([loadFont('ui_font'), loadFont('ui_font_small')]).then(loaded).catch(function (e) {
      console.error(e);
      document.documentElement.setAttribute('data-atlas-error', String(e));
      readyResolve();
    });
  }

  function preload() {
    return Promise.all([loadFont('ui_font'), loadFont('ui_font_small')]).then(function () {
      window.MTText._preloaded = true;
      return renderAll(document);
    });
  }

  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', init);
  else init();

  window.MTText = {
    ready: readyPromise,
    setLang: setLang,
    getLang: function () { return lang; },
    renderAll: renderAll,
    renderElement: renderElement,
    measure: function (text, small) { return measure(String(text), !!small); },
    wrap: function (text, small, maxW) { return wrap(String(text), small ? 'ui_font_small' : 'ui_font', maxW); },
    fonts: A.fonts,
    preload: preload
  };
})();
