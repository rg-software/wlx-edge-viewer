/*
 * Fine-grained zoom for EdgeViewer loader pages.
 *
 * The plugin's native Ctrl +/- zoom walks a coarse hardcoded list
 * (… 0.9, 1.0, 1.1, 1.25, 1.5 …). The host still applies that jump first in
 * AcceleratorKeyPressed, then the page's keydown handler runs: we override it
 * with a finer step via the existing CMD_ZOOM host message (WebView2Backend /
 * WebViewFactory ParseAndPostMessage -> controller->put_ZoomFactor).
 *
 * Ctrl+wheel is handled page-side (preventDefault stops the engine's default
 * zoom). Ctrl+0 or clicking the percentage badge resets to 100%. The small
 * toolbar in the top-left corner also has clickable - / + buttons and, on
 * pages that define window.__evRefresh, a refresh button that reloads the
 * document content from disk (e.g. Markdown-family loader pages).
 * Each page load starts at 100% so a zoom left over from a previous run can
 * never make the next document unreadable; when KeepZoom is on, the plugin's
 * restored factor is applied before this script runs and is reset here.
 */
(function () {
  if (!window.chrome || !window.chrome.webview || typeof window.chrome.webview.postMessage !== 'function') return;

  var STEP = 1.01;          // 1% per step for fine-grained zoom
  var MIN = 0.1, MAX = 5.0;
  var zoom = 1.0;
  var badge = null;
  var bar = null;
  var refreshStatus = null;
  var statusTimer = 0;
  var dark = false;
  try {
    var bg = window.getComputedStyle ? getComputedStyle(document.body).backgroundColor : '';
    var m = /rgba?\((\d+),\s*(\d+),\s*(\d+)/.exec(bg || '');
    if (m) dark = (Number(m[1]) * 0.299 + Number(m[2]) * 0.587 + Number(m[3]) * 0.114) < 128;
    if (window.__evIsDark) dark = true;
  } catch (e) {}
  var hoverBg = dark ? 'rgba(255,255,255,0.10)' : 'rgba(0,0,0,0.08)';

  function updateBadge() {
    if (badge) badge.textContent = Math.round(zoom * 100) + '%';
  }

  function apply(next, source) {
    next = Math.min(MAX, Math.max(MIN, Math.round(next * 1000) / 1000));
    zoom = next;
    try { window.chrome.webview.postMessage('CMD_ZOOM|' + zoom); } catch (e) {}
    updateBadge();
    try { window.dispatchEvent(new CustomEvent('ev-zoom', { detail: { zoom: zoom, source: source || 'user' } })); } catch (e) {}
  }

  function resetZoom() { apply(1.0, 'user'); }

  window.__evFineZoom = { get: function () { return zoom; }, apply: apply, reset: resetZoom };

  function isZoomIn(e) {
    return e.key === '+' || e.key === '=' || e.code === 'Equal' || e.code === 'NumpadAdd';
  }
  function isZoomOut(e) {
    return e.key === '-' || e.key === '_' || e.code === 'Minus' || e.code === 'NumpadSubtract';
  }
  function isReset(e) {
    return e.key === '0' || e.code === 'Digit0' || e.code === 'Numpad0';
  }

  window.addEventListener('keydown', function (e) {
    if (!e.ctrlKey || e.altKey || e.metaKey) return;
    if (isZoomIn(e)) { e.preventDefault(); e.stopPropagation(); apply(zoom * STEP); }
    else if (isZoomOut(e)) { e.preventDefault(); e.stopPropagation(); apply(zoom / STEP); }
    else if (isReset(e)) { e.preventDefault(); e.stopPropagation(); resetZoom(); }
  }, true);

  window.addEventListener('wheel', function (e) {
    if (!e.ctrlKey) return;
    e.preventDefault();
    if (e.deltaY < 0) apply(zoom * STEP);
    else if (e.deltaY > 0) apply(zoom / STEP);
  }, { passive: false, capture: true });

  function styleButton(b) {
    b.addEventListener('mouseenter', function () { if (!b.disabled) b.style.background = hoverBg; });
    b.addEventListener('mouseleave', function () { b.style.background = 'transparent'; });
  }

  function showRefreshStatus(ok, text) {
    if (!refreshStatus) return;
    if (statusTimer) clearTimeout(statusTimer);
    refreshStatus.textContent = (ok ? '✓ ' : '✕ ') + text;
    refreshStatus.style.color = ok
      ? (dark ? '#7CCF8A' : '#1F7A3D')
      : (dark ? '#FF6B68' : '#B02A37');
    refreshStatus.style.display = 'inline-block';
    statusTimer = setTimeout(function () {
      statusTimer = 0;
      refreshStatus.style.display = 'none';
    }, 2200);
  }

  function makeButton(id, html, title, onClick) {
    var b = document.createElement('button');
    b.id = id;
    b.type = 'button';
    b.title = title;
    b.setAttribute('aria-label', title);
    b.style.cssText = 'display:inline-flex;align-items:center;justify-content:center;height:20px;min-width:20px;padding:0 4px;border:0;border-radius:3px;background:transparent;color:inherit;font:12px/20px sans-serif;cursor:pointer;';
    b.innerHTML = html;
    b.addEventListener('click', function (e) { e.preventDefault(); e.stopPropagation(); onClick(); });
    styleButton(b);
    return b;
  }

  function createBadge() {
    if (bar || !document.body) return;
    bar = document.createElement('div');
    bar.id = 'ev-zoom-bar';
    bar.style.cssText = 'position:fixed;left:10px;top:9px;z-index:9999;display:inline-flex;align-items:center;gap:1px;padding:1px;border-radius:4px;background:' +
      (dark ? 'rgba(169,183,198,0.14)' : 'rgba(128,128,128,0.16)') + ';color:' + (dark ? '#A9B7C6' : '#555') + ';user-select:none;opacity:0.75;';
    bar.addEventListener('mouseenter', function () { bar.style.opacity = '1'; });
    bar.addEventListener('mouseleave', function () { bar.style.opacity = '0.75'; });

    var minus = makeButton('ev-zoom-out', '&#8722;', 'Zoom out (Ctrl+−)', function () { apply(zoom / STEP); });
    minus.style.fontSize = '14px';
    minus.style.fontWeight = 'bold';

    badge = makeButton('ev-zoom-reset', '', 'Zoom 100% — reset (Ctrl+0)', resetZoom);
    badge.style.minWidth = '38px';
    badge.style.font = '11px/20px sans-serif';

    var plus = makeButton('ev-zoom-in', '+', 'Zoom in (Ctrl++)', function () { apply(zoom * STEP); });
    plus.style.fontSize = '14px';
    plus.style.fontWeight = 'bold';

    bar.appendChild(minus);
    bar.appendChild(badge);
    bar.appendChild(plus);

    // Refresh is offered only where the page knows how to re-read its file.
    if (typeof window.__evRefresh === 'function') {
      var refresh = makeButton('ev-refresh',
        '<svg width="13" height="13" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><polyline points="23 4 23 10 17 10"/><path d="M20.49 15a9 9 0 1 1-2.12-9.36L23 10"/></svg>',
        'Reload file (F2 in Total Commander Lister; F5 in browser)', function () {
          if (refresh.disabled) return;
          refresh.disabled = true;
          refresh.style.opacity = '0.4';
          if (refreshStatus) refreshStatus.style.display = 'none';
          Promise.resolve().then(function () { return window.__evRefresh(); })
            .then(function (res) { if (res !== false) showRefreshStatus(true, 'File reloaded'); })
            .catch(function () { showRefreshStatus(false, 'Reload failed'); })
            .then(function () {
              refresh.disabled = false;
              refresh.style.opacity = '';
            });
        });
      bar.appendChild(refresh);
      refreshStatus = document.createElement('span');
      refreshStatus.id = 'ev-refresh-status';
      refreshStatus.setAttribute('role', 'status');
      refreshStatus.setAttribute('aria-live', 'polite');
      refreshStatus.style.cssText = 'display:none;line-height:20px;font:11px/20px sans-serif;padding:0 3px;white-space:nowrap;';
      bar.appendChild(refreshStatus);
    }

    if (window.__evMinimap && typeof window.__evMinimap.openSettings === 'function') {
      var gear = makeButton('ev-zoom-settings-btn', '&#9881;', 'Minimap settings', function () {
        window.__evMinimap.openSettings();
      });
      gear.style.fontSize = '13px';
      bar.appendChild(gear);
    }

    document.body.appendChild(bar);
    updateBadge();
  }

  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', createBadge);
  else createBadge();

  // Start every document at 100%. This intentionally overrides a zoom left
  // over from a previous document so the next file is never unexpectedly
  // scaled; the host applies KeepZoom before this script runs and this reset
  // keeps the toolbar badge and the WebView factor in sync.
  apply(1.0, 'load');
})();
