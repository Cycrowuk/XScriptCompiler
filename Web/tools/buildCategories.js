#!/usr/bin/env node
// buildCategories.js — extracts the in-game script command menu (se_cmdmenudef) into a category tree.
//
//   node tools/buildCategories.js <script_def.h> <scriptengine.h> <language.xml> [out.json]
//
// * script_def.h    — "#define SCRIPT_CMD_NAME 123" gives each name its command id
// * scriptengine.h  — contains the se_cmdmenudef = { ... } menu layout
// * language.xml    — text pages 2005, 302005, 352005, 382005, 392005 give each group its title
//
// Output (JSON): { categories: [{ id, textId, name, parent, order, commandIds: [...] }], unknown: [...] }
// The tree is flattened: `parent` is the id of the parent category (null at the top).
import fs from 'fs';

const [defFile, engineFile, langFile, outFile = 'categories.json'] = process.argv.slice(2);
if (!defFile || !engineFile || !langFile) {
  console.error('usage: node buildCategories.js <script_def.h> <scriptengine.h> <language.xml> [out.json]');
  process.exit(1);
}

// ── 1. command ids from the #defines ────────────────────────────────────────
const ids = new Map();
for (const line of fs.readFileSync(defFile, 'latin1').split(/\r?\n/)) {
  const m = line.match(/^\s*#define\s+(SCRIPT_[A-Za-z0-9_]+)\s+(\d+)\b/);
  if (m) ids.set(m[1], Number(m[2]));
}

const lower = new Map([...ids.keys()].map(k => [k.toUpperCase(), k]));

// ── 2. the menu block ───────────────────────────────────────────────────────
const src = fs.readFileSync(engineFile, 'latin1');
const start = src.indexOf('se_cmdmenudef = {');
if (start < 0) throw new Error('se_cmdmenudef not found');
// strip comments inside the block while tokenising
const tokens = [];
let i = src.indexOf('{', start), depth = 0;
for (; i < src.length; i++) {
  const c = src[i];
  if (c === '/' && src[i + 1] === '/') { while (i < src.length && src[i] !== '\n') i++; continue; }
  if (c === '/' && src[i + 1] === '*') { i = src.indexOf('*/', i) + 1; continue; }
  if (c === '{') { depth++; tokens.push('{'); }
  else if (c === '}') { depth--; tokens.push('}'); if (depth === 0) break; }
  else if (/[A-Za-z0-9_]/.test(c)) {
    let j = i; while (j < src.length && /[A-Za-z0-9_]/.test(src[j])) j++;
    tokens.push(src.slice(i, j)); i = j - 1;
  }
}

// grammar:  group := '{' textId (item | group)* '}'      item := IDENTIFIER
let pos = 0;
function parseGroup() {
  if (tokens[pos++] !== '{') throw new Error('expected {');
  const group = { textId: Number(tokens[pos++]), items: [], groups: [] };
  while (tokens[pos] !== '}') {
    if (tokens[pos] === '{') group.groups.push(parseGroup());
    else group.items.push(tokens[pos++]);
  }
  pos++; // }
  return group;
}
const root = parseGroup();

// ── 3. titles from the text pages ───────────────────────────────────────────
const xml = fs.readFileSync(langFile, 'utf8');
const text = new Map();
const unescape = s => s.replace(/&lt;/g, '<').replace(/&gt;/g, '>').replace(/&quot;/g, '"').replace(/&apos;/g, "'").replace(/&amp;/g, '&');
for (const page of [2005, 302005, 352005, 382005, 392005]) {   // later pages add to / override earlier ones
  const m = xml.match(new RegExp(`<page id="${page}"[^>]*>([\\s\\S]*?)</page>`));
  if (!m) { console.error(`warning: text page ${page} not found`); continue; }
  for (const t of m[1].matchAll(/<t id="(\d+)">([\s\S]*?)<\/t>/g)) text.set(Number(t[1]), unescape(t[2]).trim());
}

// ── 4. flatten ──────────────────────────────────────────────────────────────
const categories = [];
const unknown = [];
const missingText = [];
function walk(group, parent, path) {
  const name = text.get(group.textId) ?? `Group ${group.textId}`;
  if (!text.has(group.textId)) missingText.push(group.textId);
  const id = group.textId === 0 && !parent ? 'root' : String(group.textId);
  const cat = { id, textId: group.textId, name, parent, order: categories.length, commandIds: [] };
  categories.push(cat);
  for (const item of group.items) {
    // the game source has a few names whose letter case differs from the #define, so fall back to a case-insensitive match
    const key = ids.has(item) ? item : lower.get(item.toUpperCase());
    if (key) cat.commandIds.push(ids.get(key));
    else unknown.push({ category: id, item });
  }
  for (const child of group.groups) walk(child, id, `${path}/${id}`);
}
walk(root, null, '');

// root only wraps the groups; drop it and promote its children
const top = categories.filter(c => c.id !== 'root').map(c => (c.parent === 'root' ? { ...c, parent: null } : c));
const used = new Set(top.flatMap(c => c.commandIds));
fs.writeFileSync(outFile, JSON.stringify({ categories: top, unknown, missingText: [...new Set(missingText)] }, null, 1));
console.log(`${top.length} categories, ${used.size} distinct commands placed, ${unknown.length} names without an id, ${new Set(missingText).size} groups without a title`);
