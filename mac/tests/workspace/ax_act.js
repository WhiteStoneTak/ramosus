// osascript -l JavaScript ax_act.js <pid> <role> <name prefix> <action>
function run(argv) {
  const [proc, role, label, action] = argv;
  const se = Application('System Events');
  const p = se.processes.whose({unixId: parseInt(proc)})[0];
  let found = false;
  function walk(el, depth) {
    if (found || depth > 16) return;
    let r = '', n = '', d = '';
    try { r = el.role(); } catch (e) {}
    try { n = el.name() || ''; } catch (e) {}
    try { d = el.description() || ''; } catch (e) {}
    if (r === role && (n.startsWith(label) || d.startsWith(label))) {
      el.actions.byName(action).perform();
      found = true;
      return;
    }
    // Web content holds none of the browser's controls, and walking it is
    // most of the time (seconds per page).
    if (r === 'AXWebArea') return;
    let kidCount = 0;
    try { kidCount = el.uiElements().length; } catch (e) {}
    for (let i = 0; i < kidCount && !found; i++) walk(el.uiElements[i], depth + 1);
  }
  const count = p.windows().length;
  for (let i = 0; i < count && !found; i++) walk(p.windows[i], 0);
  return found ? 'ok' : 'none';
}
