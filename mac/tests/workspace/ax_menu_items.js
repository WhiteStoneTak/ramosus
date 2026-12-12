// osascript -l JavaScript ax_menu_items.js <pid>: the names of the open menus'
// items (context menus included), one per line. With "close" as the second
// argument, cancels those menus afterwards (no keystroke needed).
function run(argv) {
  const se = Application('System Events');
  const p = se.processes.whose({unixId: parseInt(argv[0])})[0];
  const out = [];
  function walk(el, depth) {
    if (depth > 6) return;
    let r = '', n = '';
    try { r = el.role(); } catch (e) {}
    if (r === 'AXMenuItem') {
      try { n = el.name() || el.title() || ''; } catch (e) {}
      out.push(n);
    }
    let k = 0; try { k = el.uiElements().length; } catch (e) {}
    for (let i = 0; i < k; i++) walk(el.uiElements[i], depth + 1);
  }
  let menus = [];
  try { menus = p.menus(); } catch (e) {}
  for (const m of menus) walk(m, 0);
  const found = [];
  function menusIn(el, depth) {
    if (depth > 4) return;
    let r = ''; try { r = el.role(); } catch (e) {}
    if (r === 'AXMenu') { found.push(el); return; }
    let k = 0; try { k = el.uiElements().length; } catch (e) {}
    for (let i = 0; i < k; i++) menusIn(el.uiElements[i], depth + 1);
  }
  const c = p.windows().length;
  for (let i = 0; i < c; i++) walk(p.windows[i], 0);
  if (argv[1] === 'close') {
    for (const m of menus) found.push(m);
    const w = p.windows().length;
    for (let i = 0; i < w; i++) menusIn(p.windows[i], 0);
    for (const m of found) { try { m.actions.byName('AXCancel').perform(); } catch (e) {} }
  }
  return out.join('\n');
}
