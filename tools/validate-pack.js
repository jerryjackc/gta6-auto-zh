#!/usr/bin/env node
// Validate the Auto-ZH language pack (CFPA-style CI checks).
// Usage: node tools/validate-pack.js
'use strict';
const fs = require('fs');
const path = require('path');

const ROOT = path.resolve(__dirname, '..');
const PACK = path.join(ROOT, 'pack');
let errors = 0;
let warnings = 0;
function fail(msg) { console.error('ERROR: ' + msg); errors++; }
function warn(msg) { console.warn('WARN:  ' + msg); warnings++; }
function readJson(file) {
  try { return JSON.parse(fs.readFileSync(file, 'utf8').replace(/^\uFEFF/, '')); }
  catch (e) { fail(path.relative(ROOT, file) + ': invalid JSON: ' + e.message); return null; }
}
function placeholders(s) {
  return (String(s).match(/%(?:%|[-+0-9.]*[sdif])/g) || []).sort().join(',');
}
function safeRel(p) {
  if (typeof p !== 'string' || !p) return false;
  const norm = p.replace(/\\/g, '/');
  if (norm.startsWith('/') || /^[A-Za-z]:/.test(norm)) return false;
  return !norm.split('/').includes('..');
}

const manifestPath = path.join(PACK, 'manifest.json');
if (!fs.existsSync(manifestPath)) { fail('pack/manifest.json is missing'); process.exit(1); }
const manifest = readJson(manifestPath);
if (!manifest) process.exit(1);
if (manifest.schema !== 1) fail('manifest.schema must be 1');
if (!manifest.version) fail('manifest.version is required');
if (!Array.isArray(manifest.files) || manifest.files.length === 0) fail('manifest.files must be a non-empty array');

let totalStrings = 0, totalRules = 0, totalLabels = 0;
const seenFiles = new Set();
for (const rel of manifest.files || []) {
  if (!safeRel(rel)) { fail('unsafe manifest file path: ' + rel); continue; }
  if (seenFiles.has(rel)) { fail('duplicate manifest file: ' + rel); continue; }
  seenFiles.add(rel);
  const file = path.join(PACK, rel);
  if (!fs.existsSync(file)) { fail('missing pack file: ' + rel); continue; }
  const pack = readJson(file);
  if (!pack) continue;
  const where = rel + ': ';
  if (pack.schema !== 1) fail(where + 'schema must be 1');
  if (!pack.id) fail(where + 'id is required');
  if (!pack.type) fail(where + 'type is required');
  if (pack.type === 'kerosene-locale' || pack.type === 'vise-locale') {
    if (!pack.strings || typeof pack.strings !== 'object' || Array.isArray(pack.strings)) { fail(where + 'strings object is required'); continue; }
    const keys = Object.keys(pack.strings);
    if (keys.length === 0) warn(where + 'no strings');
    for (const en of keys) {
      const zh = pack.strings[en];
      if (typeof zh !== 'string' || !zh.trim()) { fail(where + 'empty translation for ' + JSON.stringify(en)); continue; }
      if (placeholders(en) !== placeholders(zh)) {
        fail(where + 'placeholder mismatch: ' + JSON.stringify(en) + ' => ' + JSON.stringify(zh));
      }
      if (zh === en && /[A-Za-z]{3,}/.test(en)) warn(where + 'untranslated value: ' + JSON.stringify(en));
      totalStrings++;
    }
  } else if (pack.type === 'file-patch') {
    if (pack.detect && !Array.isArray(pack.detect)) fail(where + 'detect must be an array');
    for (const d of pack.detect || []) if (!safeRel(d)) fail(where + 'unsafe detect path: ' + d);
    for (const f of pack.files || []) {
      if (!safeRel(f.path)) fail(where + 'unsafe file path: ' + f.path);
      if (typeof f.content !== 'string' || !f.content) fail(where + 'file content required: ' + f.path);
    }
    for (const p of pack.patches || []) {
      if (!safeRel(p.path)) fail(where + 'unsafe patch path: ' + p.path);
      if (typeof p.from !== 'string' || !p.from) fail(where + 'patch.from required for ' + p.path);
      if (typeof p.to !== 'string') fail(where + 'patch.to required for ' + p.path);
      if (p.from === p.to) fail(where + 'patch.from equals patch.to for ' + p.path);
      totalRules++;
    }
  } else if (pack.type === 'binary-patch') {
    if (pack.detect && !Array.isArray(pack.detect)) fail(where + 'detect must be an array');
    for (const d of pack.detect || []) if (!safeRel(d)) fail(where + 'unsafe detect path: ' + d);
    if (!Array.isArray(pack.patches) || pack.patches.length === 0) fail(where + 'patches array is required');
    for (const p of pack.patches || []) {
      if (!safeRel(p.path)) fail(where + 'unsafe patch path: ' + p.path);
      if (typeof p.from_base64 !== 'string' || !p.from_base64) { fail(where + 'from_base64 required for ' + p.path); continue; }
      if (typeof p.to_base64 !== 'string' || !p.to_base64) { fail(where + 'to_base64 required for ' + p.path); continue; }
      if (p.offset !== undefined && (!Number.isInteger(p.offset) || p.offset < 0)) fail(where + 'offset must be a non-negative integer for ' + p.path);
      const from = Buffer.from(p.from_base64, 'base64');
      const to = Buffer.from(p.to_base64, 'base64');
      if (from.length === 0) fail(where + 'empty from_base64 for ' + p.path);
      if (from.length !== to.length) fail(where + 'binary patch must preserve byte length: ' + p.path + ' (' + from.length + ' vs ' + to.length + ')');
      totalRules++;
    }
  } else if (pack.type === 'game-labels') {
    if (!Array.isArray(pack.labels)) { fail(where + 'labels array is required'); continue; }
    for (const l of pack.labels) {
      if (!l || typeof l !== 'object') { fail(where + 'bad label entry'); continue; }
      if (!l.text || typeof l.text !== 'string') fail(where + 'label text required');
      if (!l.label && !l.hash) fail(where + 'label needs label or hash');
      if (l.text && Buffer.byteLength(l.text, 'utf8') > 500) fail(where + 'label text longer than 500 bytes');
      totalLabels++;
    }
  } else {
    fail(where + 'unknown pack type: ' + pack.type);
  }
}

// Warn about JSON files in packs/ that are not listed in the manifest.
const packsDir = path.join(PACK, 'packs');
if (fs.existsSync(packsDir)) {
  for (const name of fs.readdirSync(packsDir)) {
    const rel = 'packs/' + name;
    if (!seenFiles.has(rel) && name.endsWith('.json')) warn('not listed in manifest: ' + rel);
  }
}

console.log(`Pack ${manifest.version}: ${manifest.files.length} file(s), ${totalStrings} string(s), ${totalRules} patch rule(s), ${totalLabels} label(s). ${errors} error(s), ${warnings} warning(s).`);
process.exit(errors ? 1 : 0);
