// osascript -l JavaScript ax_texts.js <pid>: every window's title and the
// role/name/value of its buttons and texts (Sparkle's dialogs), one per line.
// Web content is skipped.
function run(argv) {
  const p = Application('System Events').processes.whose({unixId: parseInt(argv[0])})[0];
  const out = [];
  function walk(el, depth) {
    if (depth > 12) return;
    let r = ''; try { r = el.role(); } catch (e) {}
    if (r === 'AXWebArea') return;
    if (['AXButton', 'AXRadioButton', 'AXStaticText', 'AXTextField', 'AXTextArea', 'AXProgressIndicator', 'AXHeading'].includes(r)) {
      let n = '', v = '', d = '';
      try { n = el.name() || ''; } catch (e) {}
      try { v = String(el.value() ?? ''); } catch (e) {}
      try { d = el.description() || ''; } catch (e) {}
      if (n || v || d) out.push([r, n, v, d].join('\t'));
    }
    let k = 0; try { k = el.uiElements().length; } catch (e) {}
    for (let i = 0; i < k; i++) walk(el.uiElements[i], depth + 1);
  }
  const c = p.windows().length;
  for (let i = 0; i < c; i++) {
    let t = ''; try { t = p.windows[i].name() || ''; } catch (e) {}
    out.push('== window: ' + t);
    walk(p.windows[i], 0);
  }
  return out.join('\n');
}
