// Copyright 2026 The Ramosus Authors
// SPDX-License-Identifier: MIT
//
// vite-plugin-ramosus: tags host JSX elements with the place they were written,
// so Ramosus Studio's Visual Inspector can point from a DOM node back to the
// component source ("Source mapping", STUDIO_SPEC.md 5.1).
//
//   <div className="card">   in   <root>/src/Activity.tsx, line 24, column 5
//   becomes
//   <div data-ramosus-src="src/Activity.tsx:24:5" className="card">
//
// The browser side reads the attribute with ParseSourceAttribute in
// linux/ramosus/ramosus_studio_core.h ("path:line:column"; line and column are
// 1-based, and the path is split off at the last two colons).
//
// Zero dependencies on purpose: the Babel types object is handed to the plugin
// by Babel itself, so nothing here needs to be installed next to it.

import path from 'node:path';

export const ATTRIBUTE = 'data-ramosus-src';
export const PLUGIN_NAME = 'ramosus-source';

// Production guard. The attribute leaks file layout and costs bytes, so it must
// never reach a production bundle. Any one of these signals switches it off:
//   - the Vite command is 'build' (when the caller passes it),
//   - the Vite mode is 'production' (when the caller passes it),
//   - process.env.NODE_ENV is 'production' (checked when the plugin is
//     created and again each time Babel instantiates it),
//   - Babel's own envName (BABEL_ENV || NODE_ENV) is 'production'.
// `enabled: true` cannot override any of them; `enabled: false` turns it off.
export function isDevelopment({ command, mode, enabled } = {}) {
  if (enabled === false) return false;
  if (command !== undefined && command !== 'serve') return false;
  if (mode === 'production') return false;
  if (nodeEnv() === 'production') return false;
  return true;
}

function nodeEnv() {
  return typeof process !== 'undefined' && process.env
      ? process.env.NODE_ENV
      : undefined;
}

// Returns the root-relative POSIX path for `filename`, or null when the file
// must not be tagged: no filename, a virtual module, a file outside the root,
// or a dependency under node_modules. Absolute paths are never returned.
export function relativeSourcePath(root, filename) {
  if (typeof filename !== 'string' || filename.length === 0) return null;
  // Vite ids can carry a query (?v=hash, ?import) and virtual modules start
  // with NUL; neither names a file on disk.
  if (filename.startsWith('\0')) return null;
  const queryAt = filename.search(/[?#]/);
  if (queryAt !== -1) filename = filename.slice(0, queryAt);
  if (!path.isAbsolute(filename)) return null;

  const rel = path.relative(root, filename);
  if (rel === '' || path.isAbsolute(rel)) return null;
  const parts = rel.split(path.sep);
  if (parts[0] === '..') return null;
  if (parts.includes('node_modules')) return null;
  // Newlines or quotes in a file name would make the attribute ambiguous to
  // read back; such files are simply not tagged.
  const posix = parts.join('/');
  if (/[\n\r"]/.test(posix)) return null;
  return posix;
}

// Host elements are the ones React hands to the DOM: a plain lowercase tag
// (div, button, my-widget). Components (<Card>), member expressions
// (<React.Fragment>, <motion.div>) and namespaced names (<svg:rect>) are
// skipped. Fragments (<>...</>) never reach JSXOpeningElement at all.
export function isHostTag(nameNode) {
  return !!nameNode && nameNode.type === 'JSXIdentifier' &&
      /^[a-z]/.test(nameNode.name);
}

function hasAttribute(attributes) {
  return attributes.some((attr) => attr && attr.type === 'JSXAttribute' &&
      attr.name && attr.name.type === 'JSXIdentifier' &&
      attr.name.name === ATTRIBUTE);
}

// The Babel plugin. `options.root` is the Vite root (absolute; defaults to
// process.cwd()). Pass `command` / `mode` from Vite's config function so the
// guard can see them.
export function ramosusSource(options = {}) {
  const root = path.resolve(options.root ?? process.cwd());
  const activeAtCreation = isDevelopment(options);

  return function ramosusSourcePlugin(api) {
    const t = api.types;
    const babelEnv = typeof api.env === 'function' ? api.env() : undefined;
    const active = activeAtCreation && isDevelopment(options) &&
        babelEnv !== 'production';
    if (!active) return { name: PLUGIN_NAME, visitor: {} };

    return {
      name: PLUGIN_NAME,
      visitor: {
        Program(_path, state) {
          const filename = state.filename ??
              (state.file && state.file.opts && state.file.opts.filename);
          state.ramosusRelativePath = relativeSourcePath(root, filename);
        },
        JSXOpeningElement(elementPath, state) {
          const rel = state.ramosusRelativePath;
          if (!rel) return;
          const node = elementPath.node;
          if (!isHostTag(node.name)) return;
          if (hasAttribute(node.attributes)) return;
          const start = node.loc && node.loc.start;
          // Nodes made by other plugins have no location; tagging them with a
          // guess would send the developer to the wrong line.
          if (!start || typeof start.line !== 'number' ||
              typeof start.column !== 'number') {
            return;
          }
          // Babel columns are 0-based; editors and the spec use 1-based.
          const value = `${rel}:${start.line}:${start.column + 1}`;
          // Put it first so a later {...props} spread that carries its own
          // data-ramosus-src (a wrapper forwarding a caller's tag) still wins.
          node.attributes.unshift(
              t.jsxAttribute(t.jsxIdentifier(ATTRIBUTE), t.stringLiteral(value)));
        },
      },
    };
  };
}

// Vite helper: the list to hand to @vitejs/plugin-react's `babel.plugins`.
// Empty unless Vite is serving in development, so production builds never
// even load the plugin.
//
//   export default defineConfig(({ command, mode }) => ({
//     plugins: [react({ babel: {
//       plugins: ramosusBabelPlugins({ command, mode }, { root: __dirname }),
//     } })],
//   }));
export function ramosusBabelPlugins(viteEnv = {}, options = {}) {
  const merged = { ...options, command: viteEnv.command, mode: viteEnv.mode };
  if (!isDevelopment(merged)) return [];
  return [ramosusSource(merged)];
}

export default ramosusSource;
