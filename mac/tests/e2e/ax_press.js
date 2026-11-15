// osascript -l JavaScript ax_press.js <pid> <role> <exact name or description>
// Performs AXPress on the first matching element. Prints "ok" or "none".
function run(argv) {
  const [proc, role, label] = argv;
  const se = Application('System Events');
  const p = se.processes.whose({unixId: parseInt(proc)})[0];
  let found = false;
  function walk(el, depth) {
    if (found || depth > 14) return;
    let r = '', n = '', d = '';
    try { r = el.role(); } catch (e) {}
    try { n = el.name() || ''; } catch (e) {}
    try { d = el.description() || ''; } catch (e) {}
    if (r === role && (n === label || d === label)) {
      el.actions.byName('AXPress').perform();
      found = true;
      return;
    }
    let kidCount = 0;
    try { kidCount = el.uiElements().length; } catch (e) {}
    for (let i = 0; i < kidCount && !found; i++) walk(el.uiElements[i], depth + 1);
  }
  const count = p.windows().length;
  for (let i = 0; i < count && !found; i++) walk(p.windows[i], 0);
  return found ? 'ok' : 'none';
}
