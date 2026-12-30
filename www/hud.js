(function () {
  var LOGO = 'data:image/jpeg;base64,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';
  var CSS = '.th-root{position:fixed;z-index:2147483000;display:flex;flex-direction:column;align-items:flex-end;gap:9px;touch-action:none;-webkit-user-select:none;user-select:none;font-family:-apple-system,system-ui,"SF Pro Text",Roboto,sans-serif}.th-root.local{position:absolute}.th-root[data-lado=e]{align-items:flex-start}.th-root[data-cima="1"]{flex-direction:column-reverse}.th-logo{flex:none;width:44px;height:44px;border-radius:50%;background:#000;border:1px solid rgba(255,255,255,.22);box-shadow:0 4px 14px rgba(0,0,0,.35);overflow:hidden;transition:width .22s,height .22s,opacity .2s}.th-logo img{width:100%;height:100%;object-fit:cover;display:block;pointer-events:none}.th-root.mini .th-logo{width:22px;height:22px;opacity:.4}.th-hub{display:grid;grid-template-columns:repeat(2,40px);gap:9px;justify-content:end;transform-origin:top right;transition:opacity .18s,transform .22s cubic-bezier(.2,.8,.2,1)}\
.th-root[data-lado=e] .th-hub{justify-content:start;transform-origin:top left}\
.th-hub.off{opacity:0;transform:scale(.6);pointer-events:none;display:none}\
.th-cel{position:relative;width:40px;height:40px}\
.th-b{position:absolute;top:0;right:0;display:flex;flex-direction:row-reverse;align-items:center;height:40px;max-width:40px;border-radius:20px;overflow:hidden;background:rgba(28,30,36,.62);-webkit-backdrop-filter:blur(16px) saturate(1.4);backdrop-filter:blur(16px) saturate(1.4);border:1px solid rgba(255,255,255,.14);box-shadow:0 4px 14px rgba(0,0,0,.28);transition:max-width .26s cubic-bezier(.2,.8,.2,1),background .2s;color:#fff}.th-root[data-lado=e] .th-b{flex-direction:row;left:0;right:auto}.th-b.open{z-index:5;max-width:340px;background:rgba(36,38,46,.82)}.th-b .t{white-space:nowrap;font-size:13px;font-weight:600;letter-spacing:.01em;padding:0 4px 0 15px;opacity:0;transform:translateX(8px);transition:opacity .16s,transform .26s cubic-bezier(.2,.8,.2,1)}.th-root[data-lado=e] .th-b .t{padding:0 15px 0 4px;transform:translateX(-8px)}.th-b.open .t{opacity:1;transform:none}.th-b .c{flex:none;width:38px;height:38px;display:flex;align-items:center;justify-content:center;font-size:13px;font-weight:700;font-variant-numeric:tabular-nums}.th-b .c svg{width:20px;height:20px;fill:none;stroke:#fff;stroke-width:1.8;stroke-linecap:round;stroke-linejoin:round}.th-b.press{background:rgba(70,76,92,.85)}.th-b.ok .c{color:#3ddc97}.th-b.warn .c{color:#f5b84a}.th-b.bad .c{color:#ff6b6b}';
  var CASA = '<path d="M3 11l9-8 9 8"/><path d="M5 10v10h14V10"/>';
  var MENOS = '<path d="M5 12h14"/>';
  function estilo() {
    if (document.getElementById('th-css')) return;
    var s = document.createElement('style'); s.id = 'th-css'; s.textContent = CSS; document.head.appendChild(s);
  }
  // opts: { raiz, local, chave, home(), botoes:[{simbolo, rotulo(), valor(), cor(), toque()}] }
  window.TungsHUD = {
    criar: function (opts) {
      estilo();
      var root = document.createElement('div'); root.className = 'th-root' + (opts.local ? ' local' : '');
      var pai = opts.raiz || document.body; pai.appendChild(root);
      var logo = document.createElement('div'); logo.className = 'th-logo'; logo.innerHTML = '<img src="' + LOGO + '" alt="">';
      var hub = document.createElement('div'); hub.className = 'th-hub off';
      root.appendChild(logo); root.appendChild(hub);
      var itens = [], aberto = false, mini = false;
      var CH = 'tungs_hud_' + (opts.chave || 'pos');

      function add(def) {
        var el = document.createElement('div'); el.className = 'th-b';
        var c = document.createElement('div'); c.className = 'c';
        if (def.simbolo) c.innerHTML = '<svg viewBox="0 0 24 24">' + def.simbolo + '</svg>';
        var t = document.createElement('div'); t.className = 't';
        el.appendChild(c); el.appendChild(t);
        var cel = document.createElement('div'); cel.className = 'th-cel'; cel.appendChild(el); hub.appendChild(cel);
        var it = { el: el, t: t, c: c, def: def, timer: 0 }; itens.push(it); pinta(it); return it;
      }
      function pinta(it) {
        var d = it.def;
        if (d.rotulo) it.t.textContent = d.rotulo();
        if (d.valor) { var v = d.valor(); if (v !== null && v !== undefined && v !== '') it.c.textContent = v; }
        it.el.classList.remove('ok', 'warn', 'bad');
        if (d.cor) { var k = d.cor(); if (k) it.el.classList.add(k); }
      }
      function abreRot(it) { clearTimeout(it.timer); pinta(it); it.el.classList.add('open'); }
      function fechaRot(it, ms) { clearTimeout(it.timer); it.timer = setTimeout(function () { it.el.classList.remove('open'); }, ms); }

      if (opts.home) add({ simbolo: CASA, rotulo: function () { return 'Voltar ao Tungs Cloud'; }, toque: opts.home });
      (opts.botoes || []).forEach(add);
      add({ simbolo: MENOS, rotulo: function () { return 'Minimizar'; }, toque: function () { mostraHub(false); minimiza(true); } });

      var pos = { x: 0, y: 0 };
      function area() {
        return pai === document.body ? { l: 0, t: 0, w: innerWidth, h: innerHeight } : (function () { var r = pai.getBoundingClientRect(); return { l: r.left, t: r.top, w: pai.clientWidth, h: pai.clientHeight }; })();
      }
      function mostraHub(v) { aberto = v; hub.classList.toggle('off', !v); }
      function minimiza(v) { mini = v; root.classList.toggle('mini', v); }
      function posiciona(x, y) {
        var A = area(), tam = mini ? 22 : 44;
        pos.x = Math.max(2, Math.min(A.w - 46, x)); pos.y = Math.max(2, Math.min(A.h - 46, y));
        var lado = pos.x + 22 > A.w / 2 ? 'd' : 'e';
        root.setAttribute('data-lado', lado); root.setAttribute('data-cima', pos.y + 22 > A.h / 2 ? '1' : '0');
        // âncora pela borda do lado em que está, para a logo não andar quando um texto abre
        if (lado === 'd') { root.style.left = 'auto'; root.style.right = (A.w - pos.x - 44) + 'px'; }
        else { root.style.right = 'auto'; root.style.left = pos.x + 'px'; }
        root.style.top = pos.y + 'px';
      }
      var A0 = area(), salvo = null;
      try { salvo = JSON.parse(localStorage.getItem(CH) || 'null'); } catch (e) {}
      posiciona(salvo ? salvo.x : A0.w - 56, salvo ? salvo.y : 12);

      var arr = null;
      logo.addEventListener('pointerdown', function (e) {
        arr = { sx: e.clientX, sy: e.clientY, ox: pos.x, oy: pos.y, mov: false };
        try { logo.setPointerCapture(e.pointerId); } catch (_) {}
      });
      logo.addEventListener('pointermove', function (e) {
        if (!arr) return;
        var dx = e.clientX - arr.sx, dy = e.clientY - arr.sy;
        if (!arr.mov && Math.hypot(dx, dy) > 8) arr.mov = true;
        if (arr.mov) { if (aberto) mostraHub(false); posiciona(arr.ox + dx, arr.oy + dy); }
      });
      function fimArr(cancel) {
        if (!arr) return; var a = arr; arr = null;
        if (a.mov) {
          var A = area(); posiciona(pos.x + 22 < A.w / 2 ? 6 : A.w - 50, pos.y);
          try { localStorage.setItem(CH, JSON.stringify({ x: pos.x, y: pos.y })); } catch (e) {}
        } else if (!cancel) {
          if (mini) minimiza(false); else mostraHub(!aberto);
        }
      }
      logo.addEventListener('pointerup', function () { fimArr(false); });
      logo.addEventListener('pointercancel', function () { fimArr(true); });

      // botões do Hub: toque executa, passar o dedo abre o texto
      var ativo = null, ini = null, moveu = false;
      function sob(x, y) { var e = document.elementFromPoint(x, y), b = e && e.closest && e.closest('.th-b'); return itens.filter(function (i) { return i.el === b; })[0] || null; }
      hub.addEventListener('pointerdown', function (e) {
        var it = sob(e.clientX, e.clientY); if (!it) return;
        ini = ativo = it; moveu = false; it.el.classList.add('press'); abreRot(it);
        try { hub.setPointerCapture(e.pointerId); } catch (_) {}
      });
      hub.addEventListener('pointermove', function (e) {
        if (!ativo) { if (e.pointerType === 'mouse') { var h = sob(e.clientX, e.clientY); if (h) { abreRot(h); fechaRot(h, 1400); } } return; }
        var it = sob(e.clientX, e.clientY);
        if (it && it !== ativo) { ativo.el.classList.remove('press'); fechaRot(ativo, 500); ativo = it; moveu = true; it.el.classList.add('press'); abreRot(it); }
      });
      function solta(cancel) {
        if (!ativo) return; var it = ativo; ativo = null; it.el.classList.remove('press');
        if (!cancel && it === ini && !moveu && it.def.toque) { it.def.toque(); pinta(it); }
        fechaRot(it, 1300); ini = null;
      }
      hub.addEventListener('pointerup', function () { solta(false); });
      hub.addEventListener('pointercancel', function () { solta(true); });

      return { atualizar: function () { if (aberto) itens.forEach(pinta); }, fecha: function () { mostraHub(false); }, aberto: function () { return aberto; }, raiz: root };
    }
  };
})();
