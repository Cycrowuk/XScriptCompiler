import express from 'express';
import cors from 'cors';
import fs from 'fs';
import path from 'path';
import { fileURLToPath } from 'url';
import { loadDatabase, score } from './db.js';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const PORT = Number(process.env.PORT || 4000);
const DATA_FILE = path.resolve(process.env.DATA_FILE || path.join(__dirname, '..', 'data', 'default_data.dat'));
const CLIENT_DIST = path.join(__dirname, '..', '..', 'client', 'dist');

let db = null;
let loadError = null;

function load() {
  try {
    const started = Date.now();
    db = loadDatabase(DATA_FILE);
    loadError = null;
    console.log(`Loaded ${path.basename(DATA_FILE)}: ${db.meta.counts.functions} functions, ${db.meta.counts.constants} constants (${Date.now() - started} ms)`);
  } catch (e) {
    loadError = e.message;
    console.error('Failed to load data file:', e.message);
  }
}
load();

// reload automatically when the data file is rebuilt (debounced)
let timer = null;
try {
  fs.watch(DATA_FILE, () => { clearTimeout(timer); timer = setTimeout(load, 500); });
} catch { /* the file may not exist yet */ }

const app = express();
app.use(cors());
app.use(express.json());

// every API call needs a loaded database
app.use('/api', (req, res, next) => (db ? next() : res.status(503).json({ error: loadError || 'Data file not loaded' })));

const page = (items, req, max = 200) => {
  const limit = Math.min(Math.max(parseInt(req.query.limit) || 50, 1), max);
  const offset = Math.max(parseInt(req.query.offset) || 0, 0);
  return { total: items.length, limit, offset, items: items.slice(offset, offset + limit) };
};
const str = v => (typeof v === 'string' ? v.trim() : '');
// list view: drop the heavy fields
const brief = f => ({ id: f.id, name: f.name, kind: f.kind, group: f.group, refTypes: f.refTypes, description: f.description, signature: f.signature, returnTypes: f.returnTypes, namespaces: f.namespaces, aliases: f.aliases });

app.get('/api/meta', (req, res) => res.json(db.meta));

app.get('/api/functions', (req, res) => {
  const q = str(req.query.q).toLowerCase();
  const { kind, group, namespace, returns, refType, category } = req.query;
  let list = db.functions;
  if (kind) list = list.filter(f => f.kind === kind);
  if (group) list = list.filter(f => f.group === group);
  if (namespace) list = list.filter(f => f.namespaces.some(n => n.namespace === namespace));
  if (returns) list = list.filter(f => f.returnTypes.includes(returns));
  if (category === '_none') list = list.filter(f => !f.categories.length);     // not in any menu category
  // only commands listed directly in the category, not those in its sub-categories
  else if (category) { const ids = db.categoryOwnIds.get(category); list = ids ? list.filter(f => ids.has(f.id)) : []; }
  if (refType) list = list.filter(f => f.refTypes.includes(refType));   // object type the method can be called on
  if (q) {
    list = list.map(f => ({ f, s: score(q, f.name, db.fnHay.get(f.id)) })).filter(x => x.s > 0)
      .sort((a, b) => b.s - a.s || a.f.name.localeCompare(b.f.name)).map(x => x.f);
  } else {
    list = [...list].sort((a, b) => a.name.localeCompare(b.name));
  }
  const p = page(list, req);
  res.json({ ...p, items: p.items.map(brief) });
});

app.get('/api/functions/:id', (req, res) => {
  const f = db.functionById.get(Number(req.params.id));
  if (!f) return res.status(404).json({ error: 'Function not found' });
  // other overloads / same name
  const sameName = db.functions.filter(o => o.name === f.name && o.id !== f.id).map(brief);
  res.json({ ...f, sameName });
});

// object types (ship, station, sector…) with how many methods can be called on each
app.get('/api/ref-types', (req, res) => {
  const counts = new Map();
  for (const f of db.functions) for (const t of f.refTypes) counts.set(t, (counts.get(t) || 0) + 1);
  res.json([...counts].map(([name, count]) => ({ name, count })).sort((a, b) => b.count - a.count));
});
app.get('/api/categories', (req, res) => res.json(db.categories));
app.get('/api/groups', (req, res) => res.json(db.groups));
app.get('/api/namespaces', (req, res) => res.json(db.namespaces));

app.get('/api/constants', (req, res) => {
  const q = str(req.query.q).toLowerCase();
  const { group, namespace, type } = req.query;
  let list = db.constants;
  if (group) list = list.filter(c => c.group === group);
  if (namespace) list = list.filter(c => c.namespace === namespace);
  if (type) list = list.filter(c => c.type === type);
  if (q) list = list.filter(c => `${c.name} ${c.description ?? ''} ${c.group}`.toLowerCase().includes(q));
  res.json(page(list, req, 500));
});
app.get('/api/constant-groups', (req, res) => res.json(db.constantGroups));

app.get('/api/datatypes', (req, res) => res.json(db.datatypes));
app.get('/api/parameter-types', (req, res) => res.json(db.pardefs));
app.get('/api/object-commands', (req, res) => res.json(db.objectCommands));
app.get('/api/properties', (req, res) => {
  const q = str(req.query.q).toLowerCase();
  res.json(q ? db.properties.filter(p => `${p.name} ${p.description}`.toLowerCase().includes(q)) : db.properties);
});
app.get('/api/macros', (req, res) => res.json(db.macros));
app.get('/api/wares', (req, res) => {
  const q = str(req.query.q).toLowerCase();
  const list = q ? db.wares.filter(w => `${w.code} ${w.name}`.toLowerCase().includes(q)) : db.wares;
  res.json(page(list, req, 500));
});
app.get('/api/scripts', (req, res) => {
  const q = str(req.query.q).toLowerCase();
  let list = q ? db.scripts.filter(s => `${s.name} ${s.description ?? ''}`.toLowerCase().includes(q)) : db.scripts;
  if (req.query.internal === '0') list = list.filter(s => !s.name.startsWith('!'));   // hide internal scripts
  // internal scripts (names starting with "!") first, then alphabetical
  list = [...list].sort((x, y) => (y.name.startsWith('!') - x.name.startsWith('!')) || x.name.localeCompare(y.name, 'en', { sensitivity: 'base' }));
  res.json(page(list, req, 5000));
});

// one box searches everything
app.get('/api/search', (req, res) => {
  const q = str(req.query.q).toLowerCase();
  if (q.length < 2) return res.json({ q, functions: [], constants: [], properties: [], scripts: [] });
  const functions = db.functions.map(f => ({ f, s: score(q, f.name, db.fnHay.get(f.id)) })).filter(x => x.s > 0)
    .sort((a, b) => b.s - a.s).slice(0, 15).map(x => brief(x.f));
  const constants = db.constants.filter(c => c.name.toLowerCase().includes(q)).slice(0, 10);
  const properties = db.properties.filter(p => p.name.toLowerCase().includes(q)).slice(0, 8);
  const scripts = db.scripts.filter(s => s.name.toLowerCase().includes(q)).slice(0, 8).map(s => ({ name: s.name, args: s.args.length }));
  res.json({ q, functions, constants, properties, scripts });
});

app.post('/api/reload', (req, res) => { load(); res.status(db ? 200 : 500).json(db ? db.meta : { error: loadError }); });

// production: serve the built React app
if (fs.existsSync(CLIENT_DIST)) {
  app.use(express.static(CLIENT_DIST));
  app.get(/^(?!\/api).*/, (req, res) => res.sendFile(path.join(CLIENT_DIST, 'index.html')));
}

// BASE_PATH=/xscript-docs lets the site live under a sub-path behind a reverse proxy that keeps the prefix
const BASE_PATH = (process.env.BASE_PATH || '').replace(/\/+$/, '');
const root = express();
root.use(BASE_PATH || '/', app);
// bind to localhost by default: the web server proxies to it, nothing else needs to reach it
const HOST = process.env.HOST || '127.0.0.1';
root.listen(PORT, HOST, () => console.log(`XScript docs on http://${HOST}:${PORT}${BASE_PATH}/  (data: ${DATA_FILE})`));
