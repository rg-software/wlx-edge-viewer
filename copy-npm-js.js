const fs = require('fs');
const path = require('path');

// [source path, target path]
const mappings = [
  // Highlight.js 
  //['node_modules/@highlightjs/cdn-assets/highlight.min.js', 'Resources/assets/highlight_js/highlight.min.js'],
  // npm package doesn't bundle every language, download full highlight.min.js from https://highlightjs.org/download
  ['node_modules/@highlightjs/cdn-assets/styles/github.min.css', 'Resources/assets/highlight_js/github.min.css'],
  ['node_modules/@highlightjs/cdn-assets/styles/github-dark.min.css', 'Resources/assets/highlight_js/github-dark.min.css'],
  ['node_modules/@highlightjs/cdn-assets/styles/default.min.css', 'Resources/assets/highlight_js/highlight.default.min.css'],
  // MathJax
  ['node_modules/mathjax/tex-svg.js', 'Resources/assets/mathjax/tex-svg.js'],
  // Mermaid
  ['node_modules/mermaid/dist/mermaid.min.js', 'Resources/assets/mermaid/mermaid.min.js'],
  // Marked
  ['node_modules/marked/lib/marked.umd.js', 'Resources/assets/markdown/marked.umd.js'],
  ['node_modules/marked-footnote/dist/index.umd.js', 'Resources/assets/markdown/marked-footnote.umd.js'],
];

let successCount = 0;

for (const [srcRel, destRel] of mappings) {
  const src = path.resolve(srcRel);
  const dest = path.resolve(destRel);

  if (!fs.existsSync(src)) {
    console.error(`❌ Source file not found: ${src}`);
    continue;
  }

  try {
    fs.mkdirSync(path.dirname(dest), { recursive: true });
    fs.copyFileSync(src, dest);
    console.log(`✅ Copied: ${path.basename(src)} → ${destRel}`);
    successCount++;
  } catch (err) {
    console.error(`💥 Copy failed: ${src} → ${destRel}`, err.message);
  }
}

if (successCount === mappings.length) {
  console.log('\n✨ All libraries updated successfully!');
} else {
  console.warn(`\n⚠️ Succeeded ${successCount}/${mappings.length}; some files may be missing.`);
}