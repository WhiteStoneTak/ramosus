// Copyright 2026 The Ramosus Authors
// SPDX-License-Identifier: MIT
//
// Tests for vite-plugin-ramosus without @babel/core: a hand-written stand-in
// for the parts of Babel the plugin touches (api.types builders, api.env(),
// the visitor calling convention and PluginPass.filename) plus a tiny walker
// over hand-built JSX ASTs. Run: node test/run.mjs
//
// This proves the plugin's own logic. It does NOT prove integration with real
// @babel/core / @vitejs/plugin-react; see README "Verification".

import assert from 'node:assert/strict';
import path from 'node:path';
import {
  ATTRIBUTE,
  isDevelopment,
  isHostTag,
  ramosusBabelPlugins,
  ramosusSource,
  relativeSourcePath,
} from '../index.js';

// ---- Babel stand-in --------------------------------------------------------

const types = {
  jsxIdentifier: (name) => ({ type: 'JSXIdentifier', name }),
  stringLiteral: (value) => ({ type: 'StringLiteral', value }),
  jsxAttribute: (name, value) => ({ type: 'JSXAttribute', name, value }),
};

function makeApi(envName = 'development') {
  return { types, env: () => envName };
}

// Minimal traversal: visits Program once, then every JSXOpeningElement in
// document order, the way Babel's visitor would.
function walk(node, visit) {
  if (!node || typeof node !== 'object') return;
  if (Array.isArray(node)) {
    node.forEach((n) => walk(n, visit));
    return;
  }
  if (typeof node.type === 'string') visit(node);
  for (const key of Object.keys(node)) {
    if (key === 'loc') continue;
    walk(node[key], visit);
  }
}

function transform(plugin, program, { filename, envName } = {}) {
  const instance = plugin(makeApi(envName));
  assert.equal(typeof instance.name, 'string');
  const state = { filename, file: { opts: { filename } } };
  const v = instance.visitor;
  if (v.Program) v.Program({ node: program }, state);
  walk(program, (node) => {
    if (node.type === 'JSXOpeningElement' && v.JSXOpeningElement) {
      v.JSXOpeningElement({ node }, state);
    }
  });
  return program;
}

// ---- AST helpers -----------------------------------------------------------

const loc = (line, column) => ({ start: { line, column }, end: { line, column } });

function el(name, { line = 1, column = 0, attributes = [], children = [], noLoc = false } = {}) {
  const nameNode = typeof name === 'string' ?
      { type: 'JSXIdentifier', name } : name;
  return {
    type: 'JSXElement',
    openingElement: {
      type: 'JSXOpeningElement',
      name: nameNode,
      attributes,
      selfClosing: children.length === 0,
      ...(noLoc ? {} : { loc: loc(line, column) }),
    },
    children,
  };
}

const fragment = (children) => ({
  type: 'JSXFragment',
  openingFragment: { type: 'JSXOpeningFragment', loc: loc(1, 0) },
  children,
});

const member = (object, property) => ({
  type: 'JSXMemberExpression',
  object: { type: 'JSXIdentifier', name: object },
  property: { type: 'JSXIdentifier', name: property },
});

const program = (...body) => ({ type: 'Program', body });

function srcOf(element) {
  const attr = element.openingElement.attributes.find(
      (a) => a.type === 'JSXAttribute' && a.name.name === ATTRIBUTE);
  return attr ? attr.value.value : undefined;
}

// ---- Test runner -----------------------------------------------------------

const ROOT = path.resolve('/synthetic/app');
const FILE = path.join(ROOT, 'src', 'Activity.tsx');
let passed = 0;
let failed = 0;

function test(name, fn) {
  const savedEnv = process.env.NODE_ENV;
  try {
    fn();
    passed++;
    console.log(`PASS ${name}`);
  } catch (e) {
    failed++;
    console.log(`FAIL ${name}\n  ${e.stack}`);
  } finally {
    if (savedEnv === undefined) delete process.env.NODE_ENV;
    else process.env.NODE_ENV = savedEnv;
  }
}

delete process.env.NODE_ENV;

test('tags a host element with relative path and 1-based line:column', () => {
  const div = el('div', { line: 24, column: 4 });
  transform(ramosusSource({ root: ROOT }), program(div), { filename: FILE });
  assert.equal(srcOf(div), 'src/Activity.tsx:24:5');
});

test('tags nested host elements, custom elements, not components', () => {
  const button = el('button', { line: 3, column: 6 });
  const custom = el('my-widget', { line: 4, column: 6 });
  const card = el('Card', { line: 2, column: 4, children: [button, custom] });
  const section = el('section', { line: 1, column: 2, children: [card] });
  transform(ramosusSource({ root: ROOT }), program(section), { filename: FILE });
  assert.equal(srcOf(section), 'src/Activity.tsx:1:3');
  assert.equal(srcOf(card), undefined);
  assert.equal(srcOf(button), 'src/Activity.tsx:3:7');
  assert.equal(srcOf(custom), 'src/Activity.tsx:4:7');
});

test('skips member expressions and namespaced names', () => {
  const frag = el(member('React', 'Fragment'));
  const motion = el(member('motion', 'div'));
  const ns = el({ type: 'JSXNamespacedName',
                  namespace: { type: 'JSXIdentifier', name: 'svg' },
                  name: { type: 'JSXIdentifier', name: 'rect' } });
  transform(ramosusSource({ root: ROOT }), program(frag, motion, ns), { filename: FILE });
  assert.equal(frag.openingElement.attributes.length, 0);
  assert.equal(motion.openingElement.attributes.length, 0);
  assert.equal(ns.openingElement.attributes.length, 0);
});

test('fragments are untouched, their host children are tagged', () => {
  const span = el('span', { line: 7, column: 2 });
  const f = fragment([span]);
  transform(ramosusSource({ root: ROOT }), program(f), { filename: FILE });
  assert.equal(f.openingFragment.attributes, undefined);
  assert.equal(srcOf(span), 'src/Activity.tsx:7:3');
});

test('keeps an existing data-ramosus-src', () => {
  const existing = types.jsxAttribute(types.jsxIdentifier(ATTRIBUTE),
      types.stringLiteral('src/Other.tsx:1:1'));
  const div = el('div', { attributes: [existing] });
  transform(ramosusSource({ root: ROOT }), program(div), { filename: FILE });
  assert.equal(div.openingElement.attributes.length, 1);
  assert.equal(srcOf(div), 'src/Other.tsx:1:1');
});

test('inserts before spreads so a forwarded attribute wins', () => {
  const spread = { type: 'JSXSpreadAttribute', argument: { type: 'Identifier', name: 'props' } };
  const div = el('div', { attributes: [spread] });
  transform(ramosusSource({ root: ROOT }), program(div), { filename: FILE });
  assert.equal(div.openingElement.attributes[0].name.name, ATTRIBUTE);
  assert.equal(div.openingElement.attributes[1], spread);
});

test('skips elements without a location', () => {
  const div = el('div', { noLoc: true });
  transform(ramosusSource({ root: ROOT }), program(div), { filename: FILE });
  assert.equal(div.openingElement.attributes.length, 0);
});

test('files outside the root, in node_modules, or virtual are not tagged', () => {
  for (const filename of [
    path.resolve('/synthetic/other/src/A.tsx'),
    path.resolve('/synthetic/app-two/src/A.tsx'),
    path.join(ROOT, 'node_modules', 'lib', 'A.jsx'),
    '\0virtual:thing',
    'src/relative.tsx',
    undefined,
  ]) {
    const div = el('div');
    transform(ramosusSource({ root: ROOT }), program(div), { filename });
    assert.equal(div.openingElement.attributes.length, 0, String(filename));
  }
});

test('never emits absolute paths; strips Vite query', () => {
  assert.equal(relativeSourcePath(ROOT, FILE + '?v=abc123'), 'src/Activity.tsx');
  assert.equal(relativeSourcePath(ROOT, ROOT), null);
  assert.equal(relativeSourcePath(ROOT, path.join(ROOT, 'src', 'a"b.tsx')), null);
  const div = el('div', { line: 2, column: 0 });
  transform(ramosusSource({ root: ROOT }), program(div), { filename: FILE });
  const value = srcOf(div);
  assert.ok(!value.startsWith('/') && !value.includes(ROOT), value);
  // The format ParseSourceAttribute expects: path, then two integers.
  assert.match(value, /^[^\n"]+:\d+:\d+$/);
});

test('root defaults to process.cwd()', () => {
  const div = el('div', { line: 1, column: 0 });
  transform(ramosusSource(), program(div),
      { filename: path.join(process.cwd(), 'x', 'Y.jsx') });
  assert.equal(srcOf(div), 'x/Y.jsx:1:1');
});

test('production guard: NODE_ENV=production at creation', () => {
  process.env.NODE_ENV = 'production';
  const plugin = ramosusSource({ root: ROOT, enabled: true });
  delete process.env.NODE_ENV;
  const div = el('div');
  transform(plugin, program(div), { filename: FILE });
  assert.equal(div.openingElement.attributes.length, 0);
});

test('production guard: NODE_ENV=production when Babel instantiates', () => {
  const plugin = ramosusSource({ root: ROOT });
  process.env.NODE_ENV = 'production';
  const div = el('div');
  transform(plugin, program(div), { filename: FILE });
  assert.equal(div.openingElement.attributes.length, 0);
});

test('production guard: Babel envName production', () => {
  const div = el('div');
  transform(ramosusSource({ root: ROOT }), program(div),
      { filename: FILE, envName: 'production' });
  assert.equal(div.openingElement.attributes.length, 0);
});

test('production guard: Vite command build / mode production', () => {
  for (const opts of [{ command: 'build' }, { mode: 'production' },
                      { command: 'serve', mode: 'production' }, { enabled: false }]) {
    const div = el('div');
    transform(ramosusSource({ root: ROOT, ...opts }), program(div), { filename: FILE });
    assert.equal(div.openingElement.attributes.length, 0, JSON.stringify(opts));
  }
  const div = el('div');
  transform(ramosusSource({ root: ROOT, command: 'serve', mode: 'development' }),
      program(div), { filename: FILE });
  assert.equal(srcOf(div), 'src/Activity.tsx:1:1');
});

test('isDevelopment and isHostTag', () => {
  assert.equal(isDevelopment(), true);
  assert.equal(isDevelopment({ command: 'serve' }), true);
  assert.equal(isDevelopment({ command: 'build' }), false);
  assert.equal(isDevelopment({ enabled: true, mode: 'production' }), false);
  assert.equal(isHostTag({ type: 'JSXIdentifier', name: 'div' }), true);
  assert.equal(isHostTag({ type: 'JSXIdentifier', name: 'Div' }), false);
  assert.equal(isHostTag({ type: 'JSXIdentifier', name: '_x' }), false);
  assert.equal(isHostTag(undefined), false);
});

test('ramosusBabelPlugins: empty for build, one plugin for serve', () => {
  assert.deepEqual(ramosusBabelPlugins({ command: 'build', mode: 'production' }, { root: ROOT }), []);
  assert.deepEqual(ramosusBabelPlugins({ command: 'serve', mode: 'production' }, { root: ROOT }), []);
  const list = ramosusBabelPlugins({ command: 'serve', mode: 'development' }, { root: ROOT });
  assert.equal(list.length, 1);
  const div = el('div', { line: 5, column: 1 });
  transform(list[0], program(div), { filename: FILE });
  assert.equal(srcOf(div), 'src/Activity.tsx:5:2');
});

console.log(`\n${passed} passed, ${failed} failed`);
process.exitCode = failed === 0 ? 0 : 1;
