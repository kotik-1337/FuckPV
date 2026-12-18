/* mock.js — переключение экранов/языка/масштаба в макетах 06_ui_design_night_crt.
 * Параметры URL: ?embed=1&screen=MAIN&lang=ru&res=1280x720&safe=1&part=1
 * Офлайн, без сети. Масштаб: ui_ui_scale = min(w/1280, h/720) (0.5 / 1.0 / 1.5). */
(function () {
  'use strict';
  function qs(name) {
    var m = new RegExp('[?&]' + name + '=([^&]*)').exec(location.search);
    return m ? decodeURIComponent(m[1]) : null;
  }
  var RES = { '640x360': [640, 360], '1280x720': [1280, 720], '1920x1080': [1920, 1080] };
  var state = {
    lang: (qs('lang') === 'en') ? 'en' : 'ru',
    screen: qs('screen'),
    res: RES[qs('res')] || null,
    embed: qs('embed') === '1',
    safe: qs('safe') === '1',
    part: qs('part') || '1'
  };
  if (state.embed) document.body.classList.add('embed');

  function showScreen(name) {
    if (!name) return;
    var target = document.getElementById('scr-' + name);
    if (!target) return;
    var all = document.querySelectorAll('.screen');
    for (var i = 0; i < all.length; i++) all[i].classList.toggle('on', all[i] === target);
    var btns = document.querySelectorAll('[data-mock-screen]');
    for (var j = 0; j < btns.length; j++) btns[j].classList.toggle('on', btns[j].getAttribute('data-mock-screen') === name);
    state.screen = name;
  }
  function setLang(l) {
    state.lang = (l === 'en') ? 'en' : 'ru';
    var btns = document.querySelectorAll('[data-mock-lang]');
    for (var i = 0; i < btns.length; i++) btns[i].classList.toggle('on', btns[i].getAttribute('data-mock-lang') === state.lang);
    if (window.MTText) return window.MTText.setLang(state.lang);
    return Promise.resolve();
  }
  function setSafe(v) {
    state.safe = !!v;
    document.body.classList.toggle('show-safe', state.safe);
    var b = document.querySelector('[data-mock-safe]');
    if (b) b.classList.toggle('on', state.safe);
  }
  function applyLayout() {
    var vp = document.querySelector('.viewport');
    var stage = document.querySelector('.stage');
    if (!vp || !stage) return;
    if (state.embed && state.res) {
      var W = state.res[0], H = state.res[1];
      var s = Math.min(W / 1280, H / 720);
      if (window.MTText && window.MTText.setScale) window.MTText.setScale(s);
      vp.style.width = W + 'px'; vp.style.height = H + 'px';
      stage.style.transform = 'scale(' + s + ')';
      var st = document.querySelector('.stage-wrap');
      if (st) { st.style.padding = '0'; st.style.width = W + 'px'; st.style.height = H + 'px'; st.style.overflow = 'hidden'; }
      return;
    }
    var top = document.querySelector('.topbar');
    var topH = top ? top.offsetHeight : 0;
    var availW = Math.max(200, window.innerWidth - 24);
    var availH = Math.max(120, window.innerHeight - topH - 24);
    var sc = Math.min(availW / 1280, availH / 720, 1.5);
    if (sc < 0.2) sc = 0.2;
    if (window.MTText && window.MTText.setScale) window.MTText.setScale(sc);
    vp.style.width = Math.ceil(1280 * sc) + 'px';
    vp.style.height = Math.ceil(720 * sc) + 'px';
    stage.style.transform = 'scale(' + sc + ')';
  }
  function init() {
    document.body.classList.toggle('show-safe', state.safe);
    var first = state.screen || (document.querySelector('.screen') ? document.querySelector('.screen').id.replace(/^scr-/, '') : null);
    if (state.part === '3' && document.getElementById('scr-COMP_3')) first = 'COMP_3';
    if (state.part === '2' && document.getElementById('scr-COMP_2')) first = 'COMP_2';
    if (state.part === '1' && document.getElementById('scr-COMP_1')) first = 'COMP_1';
    showScreen(first);
    var sbtns = document.querySelectorAll('[data-mock-screen]');
    for (var i = 0; i < sbtns.length; i++) {
      sbtns[i].addEventListener('click', function (e) {
        e.preventDefault();
        showScreen(this.getAttribute('data-mock-screen'));
      });
    }
    var lbtns = document.querySelectorAll('[data-mock-lang]');
    for (var j = 0; j < lbtns.length; j++) {
      lbtns[j].addEventListener('click', function (e) { e.preventDefault(); setLang(this.getAttribute('data-mock-lang')); });
    }
    var sb = document.querySelector('[data-mock-safe]');
    if (sb) sb.addEventListener('click', function (e) { e.preventDefault(); setSafe(!state.safe); });
    var rbtns = document.querySelectorAll('[data-mock-res]');
    for (var k = 0; k < rbtns.length; k++) {
      rbtns[k].addEventListener('click', function (e) {
        e.preventDefault();
        var key = this.getAttribute('data-mock-res');
        if (RES[key]) { state.res = RES[key]; state.embed = true; document.body.classList.add('embed'); applyLayout(); }
      });
    }
    if (window.MTText) {
      window.MTText.ready.then(function () {
        setLang(state.lang);
        applyLayout();
      });
    }
    applyLayout();
    window.addEventListener('resize', applyLayout);
  }
  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', init); else init();
  window.MTMock = { showScreen: showScreen, setLang: setLang, setSafe: setSafe, state: state, refit: applyLayout };
})();
