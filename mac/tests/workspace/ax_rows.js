// osascript -l JavaScript ax_rows.js <pid>: "role\tname\ty\theight" for buttons/radio buttons/headings.
function run(argv) {
  const se = Application('System Events');
  const p = se.processes.whose({unixId: parseInt(argv[0])})[0];
  const out = [];
  function walk(el, depth) {
    if (depth > 16) return;
    let r = '', n = '', d = '', pos = null, size = null;
    try { r = el.role(); } catch (e) {}
    if (r === 'AXRadioButton' || r === 'AXButton' || r === 'AXHeading') {
      try { n = el.name() || ''; } catch (e) {}
      try { d = el.description() || ''; } catch (e) {}
      try { pos = el.position(); size = el.size(); } catch (e) {}
      if (pos && size) out.push([r, n || d, pos[1], size[1]].join('\t'));
    }
    // Web content holds none of the browser's controls, and walking it is
    // most of the time (seconds per page).
    if (r === 'AXWebArea') return;
    let k = 0; try { k = el.uiElements().length; } catch (e) {}
    for (let i = 0; i < k; i++) walk(el.uiElements[i], depth + 1);
  }
  const c = p.windows().length;
  for (let i = 0; i < c; i++) walk(p.windows[i], 0);
  return out.join('\n');
}
