// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// Builds Shields' resources.json (adblock-rust `Vec<Resource>`) from a
// uBlock Origin source tree: the redirect resources in
// src/web_accessible_resources (indexed by src/js/redirect-resources.js) and
// the scriptlets in src/js/resources/scriptlets.js. The same conversion Brave's
// packager does (brave-core-crx-packager lib/adBlockRustUtils.js), except
// that scriptlets uBO marks `requiresTrust` are usable only from uBO's own
// lists (permission bit 0), as in uBO itself.
//
//   node assemble_resources.mjs <uBlock source dir> <output resources.json>
import fs from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [, , ubo, out] = process.argv;
if (!ubo || !out) {
  console.error('usage: node assemble_resources.mjs <uBlock dir> <out.json>');
  process.exit(2);
}
const src = path.resolve(ubo, 'src');

const MIME = {
  css: 'text/css', gif: 'image/gif', html: 'text/html',
  js: 'application/javascript', json: 'application/json', mp3: 'audio/mp3',
  mp4: 'video/mp4', png: 'image/png', txt: 'text/plain', xml: 'text/xml',
};
const TEXT = new Set(['application/javascript', 'text/html', 'text/plain']);

const resources = [];
const redirects =
    (await import(pathToFileURL(path.join(src, 'js/redirect-resources.js')))).default;
for (const [name, details] of redirects) {
  if (details.params) continue;  // adblock-rust has no use for these yet.
  // As adblock-rust's own assembler: no known extension is octet-stream.
  const dot = name.lastIndexOf('.');
  const mime = (dot >= 0 && MIME[name.slice(dot + 1)]) || 'application/octet-stream';
  let bytes = fs.readFileSync(path.join(src, 'web_accessible_resources', name));
  if (TEXT.has(mime)) bytes = Buffer.from(bytes.toString('utf8').replace(/\r/g, ''));
  const alias = details.alias ?? [];
  resources.push({
    name,
    aliases: Array.isArray(alias) ? alias : [alias],
    kind: { mime },
    content: bytes.toString('base64'),
  });
}

const { builtinScriptlets } =
    await import(pathToFileURL(path.join(src, 'js/resources/scriptlets.js')));
const names = new Set(builtinScriptlets.map(s => s.name));
for (const s of builtinScriptlets) {
  for (const dep of s.dependencies ?? []) {
    if (!names.has(dep)) throw new Error(`${s.name}: missing dependency ${dep}`);
  }
  resources.push({
    name: s.name,
    aliases: s.aliases ?? [],
    kind: { mime: 'application/javascript' },
    content: Buffer.from(s.fn.toString()).toString('base64'),
    dependencies: s.dependencies ?? [],
    permission: s.requiresTrust ? 1 : 0,
  });
}
fs.writeFileSync(out, JSON.stringify(resources));
console.log(`${resources.length} resources (${builtinScriptlets.length} scriptlets)`);
