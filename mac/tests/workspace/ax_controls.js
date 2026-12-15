// osascript -l JavaScript ax_controls.js <pid>: "role\tsubrole\tname\tvalue"
// for every button, checkbox/switch, heading and text outside web content.
function run(argv) {
  const p = Application('System Events').processes.whose({unixId: parseInt(argv[0])})[0];
  const out = [];
  const roles = ['AXButton', 'AXRadioButton', 'AXCheckBox', 'AXStaticText', 'AXHeading'];
  function walk(el, depth) {
    if (depth > 24) return;
    let r = ''; try { r = el.role(); } catch (e) {}
    if (r === 'AXWebArea') return;
    if (roles.includes(r)) {
      let n = '', v = '', d = '', s = '';
      try { n = el.name() || ''; } catch (e) {}
      try { d = el.description() || ''; } catch (e) {}
      try { v = String(el.value() ?? ''); } catch (e) {}
      try { s = el.subrole() || ''; } catch (e) {}
      if (n || d || v) out.push([r, s, n || d, v].join('\t'));
    }
    let k = 0; try { k = el.uiElements().length; } catch (e) {}
    for (let i = 0; i < k; i++) walk(el.uiElements[i], depth + 1);
  }
  const c = p.windows().length;
  for (let i = 0; i < c; i++) walk(p.windows[i], 0);
  return out.join('\n');
}
