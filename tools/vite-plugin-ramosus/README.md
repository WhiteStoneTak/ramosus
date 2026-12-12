# vite-plugin-ramosus

A development-only Babel plugin (plus a small Vite helper) that tells
**Ramosus Studio** where each DOM element was written. It has no dependencies.

## What it adds

Every host JSX element (a lowercase tag such as `div`, `button`, `my-widget`)
gets one attribute:

```jsx
// <root>/src/Activity.tsx, line 24, column 5
<div className="card">
// becomes
<div data-ramosus-src="src/Activity.tsx:24:5" className="card">
```

- The path is relative to the Vite root, always with `/`. Absolute paths are
  never emitted.
- Line and column are **1-based** (Babel's 0-based column plus one), matching
  editors.
- Left alone: components (`<Card>`), member expressions (`<React.Fragment>`,
  `<motion.div>`), namespaced names (`<svg:rect>`), fragments (`<>`), elements
  that already have `data-ramosus-src`, and nodes with no source location
  (made by other plugins).
- Not tagged at all: files outside the root, anything under `node_modules`,
  virtual modules (`\0...`), and file names containing a newline or `"`.
  A Vite query (`?v=...`) is stripped from the file name first.
- The attribute goes first among the element's attributes, so a later
  `{...props}` spread carrying its own `data-ramosus-src` wins.

## Usage (Vite + React)

```js
// vite.config.js
import { defineConfig } from 'vite';
import react from '@vitejs/plugin-react';
import { ramosusSource } from 'vite-plugin-ramosus';

const root = import.meta.dirname; // the Vite root

export default defineConfig(({ command, mode }) => ({
  plugins: [
    react({ babel: { plugins: [ramosusSource({ root, command, mode })] } }),
  ],
}));
```

Or with the helper, which returns `[]` unless Vite is serving in development,
so a production build never loads the plugin:

```js
import { ramosusBabelPlugins } from 'vite-plugin-ramosus';

export default defineConfig(({ command, mode }) => ({
  plugins: [
    react({ babel: { plugins: ramosusBabelPlugins({ command, mode }, { root }) } }),
  ],
}));
```

`ramosusSource({ root })` without `command`/`mode` also works; it then relies
on the environment checks below. `root` defaults to `process.cwd()`.

## Production guard

The attribute exposes file layout and adds bytes, so it must never reach a
production bundle. The plugin turns into a no-op when **any** of these hold:

| Signal | When checked |
|---|---|
| `command !== 'serve'` (e.g. `'build'`) | if passed |
| `mode === 'production'` | if passed |
| `process.env.NODE_ENV === 'production'` | when `ramosusSource()` is called, and again when Babel instantiates the plugin |
| Babel `api.env() === 'production'` (`BABEL_ENV` or `NODE_ENV`) | when Babel instantiates the plugin |

`enabled: false` also turns it off; `enabled: true` cannot override any of the
signals above. Passing `command` from Vite's config function is the most
reliable guard and is the recommended setup.

## How Ramosus Studio uses it

Ramosus Studio's Visual Inspector (STUDIO_SPEC.md 5.1, "Source mapping") reads
the attribute from the selected node and parses it with `ParseSourceAttribute`
in `linux/ramosus/ramosus_studio_core.h`, format `path:line:column`. The path is
split off at the **last two** colons, so a path may itself contain `:`. The
result appears in the inspector and in the "Send to Agent" handoff (clipboard
and project folder), so an agent can open the exact file and line. Studio never
writes your source files; this plugin only changes the development bundle.

## Verification

- `node test/run.mjs` exercises the plugin against a hand-written stand-in for
  the Babel API (`api.types` builders, `api.env()`, the visitor calling
  convention). No `npm install` and no downloads.
- A one-off local smoke check with an existing copy of `@babel/core` 7.29.7
  (`parserOpts.plugins: ['jsx']`) produced the expected output for development
  and nothing for `envName: 'production'`. That check is not part of this
  package.
- **Unverified:** running inside a real Vite dev server with
  `@vitejs/plugin-react` (how it passes `filename` and `envName`, and its
  Babel version), and React 19's handling of the extra attribute at runtime.

## License

MIT, © The Ramosus Authors. See `LICENSE`.
