(function () {
  var LOGO = 'data:image/jpeg;base64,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';
  var CSS = '.th-col{position:fixed;top:10px;right:10px;z-index:2147483000;display:flex;flex-direction:column;align-items:flex-end;gap:9px;touch-action:none;-webkit-user-select:none;user-select:none;font-family:-apple-system,system-ui,"SF Pro Text",Roboto,sans-serif}.th-col.local{position:absolute}.th-b{display:flex;flex-direction:row-reverse;align-items:center;height:40px;max-width:40px;border-radius:20px;overflow:hidden;background:rgba(28,30,36,.58);-webkit-backdrop-filter:blur(16px) saturate(1.4);backdrop-filter:blur(16px) saturate(1.4);border:1px solid rgba(255,255,255,.14);box-shadow:0 4px 14px rgba(0,0,0,.28);transition:max-width .26s cubic-bezier(.2,.8,.2,1),background .2s;color:#fff}.th-b.open{max-width:300px;background:rgba(36,38,46,.78)}.th-b .t{white-space:nowrap;font-size:13px;font-weight:600;letter-spacing:.01em;padding:0 4px 0 15px;opacity:0;transform:translateX(8px);transition:opacity .16s,transform .26s cubic-bezier(.2,.8,.2,1)}.th-b.open .t{opacity:1;transform:none}.th-b .c{flex:none;width:38px;height:38px;display:flex;align-items:center;justify-content:center;font-size:13px;font-weight:700;font-variant-numeric:tabular-nums}.th-b .c svg{width:20px;height:20px;fill:none;stroke:#fff;stroke-width:1.8;stroke-linecap:round;stroke-linejoin:round}.th-b.logo .c{padding:0}.th-b.logo img{width:38px;height:38px;border-radius:50%;object-fit:cover;display:block;pointer-events:none}.th-b.press{background:rgba(70,76,92,.8)}.th-b.ok .c{color:#3ddc97}.th-b.warn .c{color:#f5b84a}.th-b.bad .c{color:#ff6b6b}';
  function estilo() {
    if (document.getElementById('th-css')) return;
    var s = document.createElement('style'); s.id = 'th-css'; s.textContent = CSS; document.head.appendChild(s);
  }
  // opts: { raiz, local, logo: fn, botoes: [{ simbolo, rotulo(), valor(), cor(), toque() }] }
  window.TungsHUD = {
    criar: function (opts) {
      estilo();
      var col = document.createElement('div'); col.className = 'th-col' + (opts.local ? ' local' : '');
      (opts.raiz || document.body).appendChild(col);
      var itens = [];
      function add(def, logo) {
        var el = document.createElement('div'); el.className = 'th-b' + (logo ? ' logo' : '');
        var t = document.createElement('div'); t.className = 't';
        var c = document.createElement('div'); c.className = 'c';
        if (logo) c.innerHTML = '<img src="' + LOGO + '" alt="">'; else if (def.simbolo) c.innerHTML = '<svg viewBox="0 0 24 24">' + def.simbolo + '</svg>';
        el.appendChild(c); el.appendChild(t); col.appendChild(el);
        var it = { el: el, t: t, c: c, def: def, timer: 0, logo: logo, aberto: false };
        itens.push(it); pinta(it); return it;
      }
      function pinta(it) {
        var d = it.def;
        if (d.rotulo) it.t.textContent = d.rotulo();
        if (!it.logo && d.valor) { var v = d.valor(); if (v !== null && v !== undefined && v !== '') { it.c.textContent = v; } }
        it.el.classList.remove('ok', 'warn', 'bad');
        if (d.cor) { var k = d.cor(); if (k) it.el.classList.add(k); }
      }
      function abre(it) { clearTimeout(it.timer); it.aberto = true; pinta(it); it.el.classList.add('open'); }
      function fecha(it, atraso) { clearTimeout(it.timer); it.timer = setTimeout(function () { it.aberto = false; it.el.classList.remove('open'); }, atraso); }
      if (opts.logo) add({ rotulo: function () { return 'Tungs Cloud'; }, toque: opts.logo }, true);
      (opts.botoes || []).forEach(function (b) { add(b, false); });
      var ativo = null, ini = null, moveu = false;
      function sob(x, y) { var e = document.elementFromPoint(x, y); var b = e && e.closest && e.closest('.th-b'); return itens.filter(function (i) { return i.el === b; })[0] || null; }
      col.addEventListener('pointerdown', function (e) {
        var it = sob(e.clientX, e.clientY); if (!it) return;
        ini = it; ativo = it; moveu = false; it.el.classList.add('press'); abre(it);
        try { col.setPointerCapture(e.pointerId); } catch (_) {}
      });
      col.addEventListener('pointermove', function (e) {
        if (!ativo) { if (e.pointerType === 'mouse') { var h = sob(e.clientX, e.clientY); if (h) { abre(h); fecha(h, 1400); } } return; }
        var it = sob(e.clientX, e.clientY);
        if (it && it !== ativo) { ativo.el.classList.remove('press'); fecha(ativo, 500); ativo = it; moveu = true; it.el.classList.add('press'); abre(it); }
      });
      function solta(e, cancel) {
        if (!ativo) return;
        var it = ativo; ativo = null; it.el.classList.remove('press');
        if (!cancel && it === ini && !moveu && it.def.toque) { it.def.toque(); pinta(it); }
        fecha(it, 1300); ini = null;
      }
      col.addEventListener('pointerup', function (e) { solta(e, false); });
      col.addEventListener('pointercancel', function (e) { solta(e, true); });
      return {
        atualizar: function () { itens.forEach(function (it) { if (it.logo) return; pinta(it); }); },
        coluna: col
      };
    }
  };
})();
