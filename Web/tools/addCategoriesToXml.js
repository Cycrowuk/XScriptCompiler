#!/usr/bin/env node
// addCategoriesToXml.js — writes the command categories into the XScript XML definition files.
//
//   node addCategoriesToXml.js categories.json file1.xml [file2.xml ...]
//
// For each XML file this
//   1. replaces (or inserts, just before <Functions>) a <Categories> block: nested <Category id name/> in menu order
//   2. sets categories="101,603" on every <Function> that appears in the menu (replacing any old value)
// Line endings (LF / CRLF) and everything else in the file are left exactly as they were.
// Safe to run again: the result does not change.
import fs from 'fs';

const [catFile, ...xmlFiles] = process.argv.slice(2);
if (!catFile || !xmlFiles.length) {
  console.error('usage: node addCategoriesToXml.js categories.json file.xml [file.xml ...]');
  process.exit(1);
}
const { categories } = JSON.parse(fs.readFileSync(catFile, 'utf8'));

const esc = s => s.replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');

// command id -> [category ids] (menu order)
const byCommand = new Map();
for (const c of categories)
  for (const id of c.commandIds) {
    const list = byCommand.get(id) ?? byCommand.set(id, []).get(id);
    if (!list.includes(c.id)) list.push(c.id);
  }

function categoriesBlock(nl) {
  const kids = new Map();
  for (const c of categories) (kids.get(c.parent) ?? kids.set(c.parent, []).get(c.parent)).push(c);
  const lines = ['\t<Categories>'];
  const emit = (parent, depth) => {
    for (const c of kids.get(parent) ?? []) {
      const pad = '\t'.repeat(depth);
      const sub = kids.get(c.id);
      if (sub) { lines.push(`${pad}<Category id="${c.id}" name="${esc(c.name)}">`); emit(c.id, depth + 1); lines.push(`${pad}</Category>`); }
      else lines.push(`${pad}<Category id="${c.id}" name="${esc(c.name)}"/>`);
    }
  };
  emit(null, 2);
  lines.push('\t</Categories>');
  return lines.join(nl) + nl;
}

for (const file of xmlFiles) {
  let xml = fs.readFileSync(file, 'utf8');
  const nl = xml.includes('\r\n') ? '\r\n' : '\n';

  // 1. the Categories block
  xml = xml.replace(/[ \t]*<Categories>[\s\S]*?<\/Categories>\r?\n/, '');
  const at = xml.search(/^[ \t]*<Functions>/m);
  if (at < 0) throw new Error(`${file}: no <Functions> element`);
  xml = xml.slice(0, at) + categoriesBlock(nl) + xml.slice(at);

  // 2. the per-function attribute
  let tagged = 0, untagged = 0;
  xml = xml.replace(/<Function id="(\d+)"([^>]*?)(\s*\/?>)/g, (m, id, attrs, end) => {
    attrs = attrs.replace(/\s+categories="[^"]*"/, '');
    const list = byCommand.get(Number(id));
    if (!list) { untagged++; return `<Function id="${id}"${attrs}${end}`; }
    tagged++;
    return `<Function id="${id}"${attrs} categories="${list.join(',')}"${end}`;
  });
  fs.writeFileSync(file, xml);
  console.log(`${file}: ${categories.length} categories, ${tagged} functions tagged, ${untagged} without a category`);
}
