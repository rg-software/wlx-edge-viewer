// Shared HTML sanitiser for the loaders (load after dompurify/purify.min.js).
//
// The loaders turn file content into HTML (marked, asciidoctor, the RST
// compiler, mhtml2html, e-mail bodies) and assign it with innerHTML. A
// viewed file must not be able to run script in the loader page: the
// page talks to the host through window.chrome.webview.postMessage. So
// every such string goes through evSanitize first: scripts, event
// handler attributes, javascript: URLs, <iframe>/<object>/<embed> and
// <form> are removed; markup, styles, images and SVG are kept.
//
// Fails closed: without DOMPurify the content is shown as plain text.
(function () {
  'use strict';
  var base = {
    FORBID_TAGS: ['form', 'iframe', 'frame', 'frameset', 'object', 'embed', 'base', 'meta', 'link'],
    FORBID_ATTR: ['formaction', 'action', 'srcdoc', 'ping'],
    ALLOW_UNKNOWN_PROTOCOLS: false
  };

  function escapeText(s) {
    return String(s == null ? '' : s).replace(/[&<>"']/g, function (c) {
      return { '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c];
    });
  }

  window.evSanitize = function (html, extra) {
    if (typeof DOMPurify === 'undefined' || !DOMPurify.isSupported)
      return '<pre>' + escapeText(html) + '</pre>';
    var cfg = {};
    for (var k in base) cfg[k] = base[k];
    if (extra) for (var j in extra) cfg[j] = extra[j];
    return DOMPurify.sanitize(String(html == null ? '' : html), cfg);
  };
})();
