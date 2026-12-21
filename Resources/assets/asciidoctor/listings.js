// Highlights Asciidoctor's code listings with highlight.js without losing
// the markup Asciidoctor puts inside them: callout badges
// (<i class="conum" data-value="1"></i><b>(1)</b>, or <b class="conum">
// without :icons: font) and whatever a block's subs add.
//
// highlight.js reads a block's textContent and replaces its children, so
// a callout would come out as the bare "(1)". Each element child is
// therefore swapped for one Private Use Area character first, which
// highlight.js treats as text, and put back where that character lands.
// A listing that already holds such characters, or more elements than
// there are of them, keeps its markup and goes without colours.
(function (global) {
  'use strict';

  var FIRST = 0xE000, LAST = 0xF8FF;
  var MARKER = /([\uE000-\uF8FF])/;

  function restore(code, kept) {
    var walker = document.createTreeWalker(code, NodeFilter.SHOW_TEXT);
    var nodes = [];
    while (walker.nextNode()) nodes.push(walker.currentNode);
    nodes.forEach(function (node) {
      var parts = node.data.split(MARKER);
      if (parts.length === 1) return;
      var frag = document.createDocumentFragment();
      parts.forEach(function (part, i) {
        if (i % 2) frag.appendChild(kept[part.charCodeAt(0) - FIRST]);
        else if (part) frag.appendChild(document.createTextNode(part));
      });
      node.parentNode.replaceChild(frag, node);
    });
  }

  function highlightListing(code) {
    var elements = Array.prototype.filter.call(code.childNodes, function (n) {
      return n.nodeType === Node.ELEMENT_NODE;
    });
    if (elements.length === 0) { global.hljs.highlightElement(code); return; }
    if (MARKER.test(code.textContent) || elements.length > LAST - FIRST + 1) return;
    elements.forEach(function (el, i) {
      code.replaceChild(document.createTextNode(String.fromCharCode(FIRST + i)), el);
    });
    global.hljs.highlightElement(code);
    restore(code, elements);
  }

  global.evHighlightListings = function (root) {
    root.querySelectorAll('pre code').forEach(highlightListing);
  };
})(window);
