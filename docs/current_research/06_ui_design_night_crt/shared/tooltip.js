/* tooltip.js — всплывающие подсказки для обрезанных строк (ellipsis) и значков tip «?».
 * Офлайн, без CSS-шрифтов: содержимое тултипа рисуется тем же атласом (atlas-text.js).
 * Поведение: hover 300 мс, уход 80 мс, автоскрытие 10 с; фокус (Tab / будущий геймпад ui_layer)
 * показывает подсказку сразу; Esc скрывает. Тултип позиционируется в виртуальных px 1280x720
 * внутри safe area (64x36), при нехватке места снизу — сверху, с клампингом по горизонтали.
 * Диагностика/съёмка: ?tip=<id> открывает подсказку элемента принудительно (sticky). */
(function () {
  'use strict';
  var HOVER_DELAY = 300;
  var HIDE_DELAY = 80;
  var AUTO_HIDE = 10000;
  var TIP_MAX_W = 360;
  var SAFE = { l: 64, t: 36, r: 1216, b: 684 };

  var tipEl = null;
  var tipSpan = null;
  var anchor = null;
  var showTimer = null;
  var hideTimer = null;
  var autoTimer = null;
  var forced = false;

  function now() { return (window.performance && performance.now) ? performance.now() : Date.now(); }

  function resolveText(el) {
    if (!el) return '';
    var lang = (window.MTText && window.MTText.getLang) ? window.MTText.getLang() : 'ru';
    if (el.hasAttribute('data-tip-ru') || el.hasAttribute('data-tip-en')) {
      var tr = el.getAttribute('data-tip-ru');
      var te = el.getAttribute('data-tip-en');
      var tv = (lang === 'en') ? (te !== null ? te : tr) : (tr !== null ? tr : te);
      if (tv) return tv;
    }
    if (el.getAttribute('data-ellipsis-active') === '1') {
      var r = el.getAttribute('data-ru');
      var e = el.getAttribute('data-en');
      if (r !== null || e !== null) return (lang === 'en') ? (e !== null ? e : r) : (r !== null ? r : e);
      return el.getAttribute('data-text') || el.getAttribute('data-full-text') || '';
    }
    return el.getAttribute('data-tooltip') || '';
  }

  function ensureTip() {
    if (tipEl) return tipEl;
    var host = document.querySelector('.stage') || document.body;
    tipEl = document.createElement('div');
    tipEl.className = 'mt-tooltip';
    tipEl.setAttribute('role', 'tooltip');
    tipEl.setAttribute('aria-hidden', 'true');
    tipSpan = document.createElement('span');
    tipSpan.className = 'tt-text sm';
    tipEl.appendChild(tipSpan);
    host.appendChild(tipEl);
    return tipEl;
  }

  function closestTarget(node) {
    if (!node || node.nodeType !== 1) return null;
    var el = node.closest ? node.closest('[data-ellipsis],[data-tip-ru],[data-tip-en],[data-tooltip]') : null;
    if (!el) return null;
    if (el.hasAttribute('data-ellipsis') && el.getAttribute('data-ellipsis-active') !== '1') return null;
    return el;
  }

  function place(a) {
    var stage = document.querySelector('.stage');
    var sr = stage ? stage.getBoundingClientRect() : { left: 0, top: 0, width: 1280, height: 720 };
    var s = sr.width / 1280 || (window.MTText ? window.MTText.getScale() : 1) || 1;
    var ar = a.getBoundingClientRect();
    var ax = (ar.left - sr.left) / s;
    var ay = (ar.top - sr.top) / s;
    var ah = ar.height / s;
    tipEl.style.maxWidth = (TIP_MAX_W + 24) + 'px';
    tipEl.style.left = '0px';
    tipEl.style.top = '0px';
    tipEl.style.display = 'block';
    tipEl.style.visibility = 'hidden';
    var tr = tipEl.getBoundingClientRect();
    var tw = tr.width / s;
    var th = tr.height / s;
    var left = ax;
    if (left + tw > SAFE.r) left = SAFE.r - tw;
    if (left < SAFE.l) left = SAFE.l;
    var top = ay + ah + 6;
    if (top + th > SAFE.b) {
      var above = ay - th - 6;
      top = (above >= SAFE.t) ? above : Math.max(SAFE.t, Math.min(SAFE.b - th, above));
      if (top < SAFE.t) top = SAFE.t;
    }
    if (top + th > SAFE.b && top > SAFE.t) top = Math.max(SAFE.t, SAFE.b - th);
    tipEl.style.left = Math.round(left) + 'px';
    tipEl.style.top = Math.round(top) + 'px';
    tipEl.style.visibility = 'visible';
  }

  function show(a, immediate) {
    if (!a || !window.MTText) return;
    var text = resolveText(a);
    if (!text) return;
    if (anchor && anchor !== a) {
      anchor.removeAttribute('data-tip-open');
      if (anchor.getAttribute('aria-describedby') === 'mt-tooltip') anchor.removeAttribute('aria-describedby');
    }
    anchor = a;
    ensureTip();
    tipSpan.removeAttribute('data-ru');
    tipSpan.removeAttribute('data-en');
    tipSpan.setAttribute('data-text', text);
    tipSpan.setAttribute('data-wrap', String(TIP_MAX_W));
    tipSpan.setAttribute('data-align', 'left');
    window.MTText.renderElement(tipSpan);
    tipEl.id = 'mt-tooltip';
    a.setAttribute('aria-describedby', 'mt-tooltip');
    a.setAttribute('data-tip-open', '1');
    place(a);
    tipEl.classList.add('on');
    tipEl.setAttribute('aria-hidden', 'false');
    document.documentElement.setAttribute('data-tooltip-visible', '1');
    clearTimeout(autoTimer);
    if (!forced) {
      autoTimer = setTimeout(function () { hide(); }, AUTO_HIDE);
    }
    if (immediate) {
      tipEl.setAttribute('data-tip-immediate', '1');
    }
  }

  function hide() {
    clearTimeout(showTimer);
    clearTimeout(hideTimer);
    clearTimeout(autoTimer);
    forced = false;
    if (anchor) {
      anchor.removeAttribute('data-tip-open');
      if (anchor.getAttribute('aria-describedby') === 'mt-tooltip') anchor.removeAttribute('aria-describedby');
    }
    anchor = null;
    if (tipEl) {
      tipEl.classList.remove('on');
      tipEl.setAttribute('aria-hidden', 'true');
      tipEl.style.display = 'none';
      tipEl.removeAttribute('data-tip-immediate');
    }
    if (tipSpan) {
      tipSpan.removeAttribute('data-text');
      tipSpan.removeAttribute('data-wrap');
      tipSpan.textContent = '';
    }
    document.documentElement.removeAttribute('data-tooltip-visible');
  }

  function scheduleShow(a) {
    clearTimeout(hideTimer);
    if (anchor === a && tipEl && tipEl.classList.contains('on')) return;
    clearTimeout(showTimer);
    showTimer = setTimeout(function () { show(a, false); }, HOVER_DELAY);
  }

  function scheduleHide() {
    clearTimeout(showTimer);
    if (forced) return;
    clearTimeout(hideTimer);
    hideTimer = setTimeout(hide, HIDE_DELAY);
  }

  function onOver(e) {
    var a = closestTarget(e.target);
    if (a) {
      if (anchor === a) { clearTimeout(hideTimer); return; }
      scheduleShow(a);
    } else if (anchor && !forced && !anchor.contains(e.target)) {
      scheduleHide();
    }
  }

  function onOut(e) {
    if (!anchor || forced) return;
    var a = closestTarget(e.target);
    if (a === anchor && !anchor.contains(e.relatedTarget)) scheduleHide();
  }

  function init() {
    document.addEventListener('mouseover', onOver, true);
    document.addEventListener('mouseout', onOut, true);
    document.addEventListener('focusin', function (e) {
      var a = closestTarget(e.target);
      if (a) { clearTimeout(showTimer); clearTimeout(hideTimer); show(a, true); }
    }, true);
    document.addEventListener('focusout', function (e) {
      var a = closestTarget(e.target);
      if (a && a === anchor) scheduleHide();
    }, true);
    document.addEventListener('keydown', function (e) {
      if (e.key === 'Escape' && anchor) { e.preventDefault(); hide(); }
    });
    window.addEventListener('resize', function () {
      if (!anchor) return;
      var text = resolveText(anchor);
      if (text && tipSpan && window.MTText) {
        tipSpan.setAttribute('data-text', text);
        tipSpan.setAttribute('data-wrap', String(TIP_MAX_W));
        tipSpan.setAttribute('data-align', 'left');
        window.MTText.renderElement(tipSpan);
        place(anchor);
      }
    });
  }

  function openById(id) {
    var el = document.getElementById(id);
    if (!el) return false;
    forced = true;
    clearTimeout(showTimer);
    clearTimeout(hideTimer);
    show(el, true);
    return true;
  }

  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', init);
  else init();

  window.MTTooltip = {
    show: function (el, immediate) { forced = false; show(el, immediate !== false); },
    openById: openById,
    hide: hide,
    isOpen: function () { return !!(tipEl && tipEl.classList.contains('on')); },
    anchor: function () { return anchor; },
    timings: { hoverDelayMs: HOVER_DELAY, hideDelayMs: HIDE_DELAY, autoHideMs: AUTO_HIDE },
    maxWidth: TIP_MAX_W,
    safe: SAFE,
    _now: now
  };
})();
