// osascript -l JavaScript ax_studio.js <pid>: the description of each
// "Ramosus Studio" toolbar (its summary, e.g. "1 error · 1280 × 800 · Debug"),
// one per line; nothing when there is none. Web content is skipped.
function run(argv) {
  const p = Application('System Events').processes.whose({unixId: parseInt(argv[0])})[0];
  const out = [];
  function walk(el, depth) {
    if (depth > 14) return;
    let r = ''; try { r = el.role(); } catch (e) {}
    if (r === 'AXWebArea') return;
    if (r === 'AXToolbar') {
      let n = ''; try { n = el.name() || ''; } catch (e) {}
      let d = ''; try { d = el.description() || ''; } catch (e) {}
      if (n === 'Ramosus Studio' || d.indexOf('Ramosus Studio') === 0) {
        let h = ''; try { h = el.attributes.byName('AXHelp').value() || ''; } catch (e) {}
        out.push(['toolbar', n, d, h].join('\t'));
      }
    }
    let k = 0; try { k = el.uiElements().length; } catch (e) {}
    for (let i = 0; i < k; i++) walk(el.uiElements[i], depth + 1);
  }
  const c = p.windows().length;
  for (let i = 0; i < c; i++) walk(p.windows[i], 0);
  return out.join('\n');
}
