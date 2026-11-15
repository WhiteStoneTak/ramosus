// osascript -l JavaScript ax_dump.js <pid>
// Prints the accessibility tree of the process's first window, one element per
// line: depth | role | name | description | value.
function run(argv) {
  const se = Application('System Events');
  const p = se.processes.whose({unixId: parseInt(argv[0])})[0];
  const out = [];
  function walk(el, depth) {
    if (depth > 14) return;
    let role = '', name = '', desc = '', value = '';
    try { role = el.role(); } catch (e) {}
    try { name = el.name() || ''; } catch (e) {}
    try { desc = el.description() || ''; } catch (e) {}
    try { value = String(el.value() ?? ''); } catch (e) {}
    out.push(depth + '\t' + role + '\t' + name + '\t' + desc + '\t' + value);
    let n = 0;
    try { n = el.uiElements().length; } catch (e) {}
    // Index the specifier: on newer macOS uiElements() returns plain data.
    for (let i = 0; i < n; i++) walk(el.uiElements[i], depth + 1);
  }
  const count = p.windows().length;
  for (let i = 0; i < count; i++) walk(p.windows[i], 0);
  return out.join('\n');
}
