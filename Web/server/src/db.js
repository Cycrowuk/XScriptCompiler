// db.js — turns the raw sections from datParser into a documentation model with lookups and search.
import fs from 'fs';
import path from 'path';
import { parseSections } from './datParser.js';

// How the function returns a value (RetVarType in the compiler)
const RETURN_STYLES = {
  0: { key: 'none',    label: 'No return value' },
  1: { key: 'return',  label: 'Returns a value' },
  2: { key: 'noif',    label: 'Returns a value (not usable as an if condition)' },
  3: { key: 'if',      label: 'Usable as an if condition' },
  4: { key: 'start',   label: 'Can be started asynchronously (START)' },
};

// ParDef flags
const PARDEF_FLAGS = [[1, 'Constant'], [2, 'Variable'], [4, 'String'], [8, 'Integer'], [16, 'Object']];

export function loadDatabase(file, categoriesFile = path.join(path.dirname(file), 'categories.json')) {
  const buf = fs.readFileSync(file);
  const { sections: s, bytesRead, size } = parseSections(buf);
  const stat = fs.statSync(file);

  // ── lookups ────────────────────────────────────────────────────────────────
  const dtById = new Map((s.DATATYPE ?? []).map(d => [d.id, d]));
  const dtName = id => dtById.get(id)?.name || dtById.get(id)?.code || `#${id}`;
  const pardefById = new Map((s.PARDEF ?? []).map(p => [p.id, p]));
  const groupByName = new Map((s.CONSTGROUP ?? []).map(g => [g.name, g]));

  const pardefInfo = id => {
    const p = pardefById.get(id);
    if (!p) return { id, code: `#${id}`, name: `#${id}`, description: '', types: [], flags: [] };
    return {
      id, code: p.code, name: p.name, description: p.description,
      types: p.datatypes.map(dtName),
      flags: PARDEF_FLAGS.filter(([bit]) => p.flags & bit).map(([, n]) => n),
    };
  };

  // ── functions ──────────────────────────────────────────────────────────────
  const aliasesById = new Map();
  for (const a of s.GALIAS ?? []) (aliasesById.get(a.funcId) ?? aliasesById.set(a.funcId, []).get(a.funcId)).push(a.alias);
  const nsById = new Map();
  for (const n of s.NSFUNC ?? []) (nsById.get(n.funcId) ?? nsById.set(n.funcId, []).get(n.funcId)).push({ namespace: n.namespace, alias: n.alias });

  const functions = [];
  const addFunctions = (list, kind) => {
    for (const f of list ?? []) {
      const style = RETURN_STYLES[f.returnVarType] ?? RETURN_STYLES[0];
      const args = f.args.map((a, i) => ({ index: i + 1, ...pardefInfo(a.pardefId), argDescription: a.description, constGroup: a.constGroup, scriptCheck: a.scriptCheck }));
      const namespaces = nsById.get(f.id) ?? [];
      const refTypes = f.refObjTypeIds.map(dtName);
      const returnTypes = f.returnTypeIds.map(dtName);
      const fn = {
        id: f.id, name: f.name, kind, description: f.description, example: f.example,
        commandText: f.commandText, allowNull: f.allowNull, allowNullObject: f.allowNullObject,
        undefinedArgs: f.undefinedArgs, returnArg: f.returnArg, returnStyle: style.key, returnLabel: style.label,
        returnTypes, refTypes, args, aliases: aliasesById.get(f.id) ?? [], namespaces, order: f.order,
      };
      fn.signature = signature(fn);
      fn.args.forEach(a => { a.paramName = paramName(a); });
      fn.group = kind === 'object' ? (refTypes[0] ?? 'Object') : (namespaces[0]?.namespace ?? 'Global');
      functions.push(fn);
    }
  };
  addFunctions(s.GFUNC, 'global');
  addFunctions(s.OFUNC, 'object');
  const functionById = new Map(functions.map(f => [f.id, f]));

  // short parameter name from its description: "Ship type to query" -> shipTypeToQuery
  function paramName(a) {
    const words = (a.argDescription || a.name || a.code).replace(/[^A-Za-z0-9 ]+/g, ' ').split(/\s+/).filter(Boolean).slice(0, 3);
    const camel = words.map((w, i) => (i === 0 ? w.toLowerCase() : w[0].toUpperCase() + w.slice(1).toLowerCase())).join('');
    return camel || 'arg';
  }
  function signature(fn) {
    const hasResult = fn.returnTypes.length > 0 || fn.returnStyle === 'return' || fn.returnStyle === 'noif';
    const ns = fn.namespaces[0];
    const callName = ns ? `${ns.namespace}::${ns.alias}` : fn.name;
    const prefix = fn.kind === 'object' ? `$${(fn.refTypes[0] || 'object').toLowerCase()}->` : '';
    return `${hasResult ? '$result = ' : ''}${prefix}${callName}(${fn.args.map(paramName).join(', ')})`;
  }

  // ── constants ──────────────────────────────────────────────────────────────
  const constants = [];
  const constNs = new Map();
  for (const n of s.CONSTANTNS ?? []) {
    constNs.set(n.namespace, n.constants.length);
    for (const c of n.constants) constants.push({ name: `${n.namespace}::${c.code}`, code: c.code, namespace: n.namespace, group: c.group, groupDescription: groupByName.get(c.group)?.description ?? '', value: c.id, type: dtName(c.subtypeId), source: 'namespace' });
  }
  for (const c of s.CONSTANTS ?? []) constants.push({ name: c.code, code: c.code, namespace: '', group: c.group, groupDescription: groupByName.get(c.group)?.description ?? '', value: c.id, type: dtName(c.subtypeId), source: 'global' });
  for (const r of s.RACES ?? []) constants.push({ name: r.code, code: r.code, namespace: '', group: 'Races', groupDescription: '', value: r.id, type: 'Race', description: r.name || r.description, source: 'race' });
  for (const c of s.CUSTOM ?? []) {
    for (const e of c.entries) {
      constants.push({ name: c.namespace ? `${c.namespace}::${e.namespaceAlias || e.code}` : e.code, code: e.code, namespace: c.namespace, group: c.name, groupDescription: c.description, value: c.isString ? e.strId : e.intId, type: c.name, description: e.description, source: 'custom' });
    }
  }
  constants.forEach((c, i) => { c.id = i; });

  const wares = (s.WARES ?? []).map(w => ({ id: w.id, code: w.code, name: w.name, description: w.description, }));

  // ── other collections ──────────────────────────────────────────────────────
  const datatypes = (s.DATATYPE ?? []).map(d => ({ id: d.id, code: d.code, name: d.name, description: d.description, prefix: d.prefix, isObject: d.isObject }));
  const pardefs = (s.PARDEF ?? []).map(p => pardefInfo(p.id)).map((p, i) => ({ ...p, description: s.PARDEF[i].description }));
  const objectCommands = (s.OBJCMDS ?? []).map(l => ({ datatype: dtName(l.datatypeId), name: l.name, description: l.description, commands: l.commands }));
  const properties = (s.PROPERTIES ?? []).map(p => ({
    name: p.name, description: p.description,
    getter: functionById.get(p.getterId)?.name ?? null, getterId: p.getterId || null,
    setter: functionById.get(p.setterId)?.name ?? null, setterId: p.setterId || null,
    type: functionById.get(p.getterId)?.returnTypes?.join(' | ') ?? '',
  }));
  const macros = (s.MACRO ?? []).map(m => ({ name: m.name, args: m.args, hasBlock: m.hasBlock, routine: m.routine.map(r => ({ ...r, funcArgs: r.funcArgs.map(a => ({ ...a, function: functionById.get(a.funcId)?.name ?? null })) })) }));
  const scripts = (s.SCRIPTS ?? []).map(sc => ({
    name: sc.name, description: sc.description ?? '', fromXs: !!sc.fromXs, returnTypes: sc.returnTypes.map(dtName),
    args: sc.args.map(a => ({ ...pardefInfo(a.pardefId), argName: a.name, argDescription: a.description, alternatives: a.altPardefs.map(id => pardefInfo(id).name) })),
  }));

  // ── categories (the in-game command menu) ──────────────────────────────────
  // categories.json comes from tools/buildCategories.js: [{ id, name, parent, order, commandIds }]
  // A command can sit in several categories; a category includes everything in its sub-categories.
  const categoryTree = [];
  const categoryFnIds = new Map();           // category id -> Set of command ids (own + descendants)
  const categoryOwnIds = new Map();          // category id -> Set of command ids listed directly in it (no sub-categories)
  const categoriesOfFn = new Map();          // command id -> [category ids that list it directly]
  // Preferred source: the CATEGORY / CATMAP sections of the data file (data version 4+).
  // Fallback for older data files: categories.json next to it (built by tools/buildCategories.js).
  let cats = null;
  if (s.CATEGORY?.length) {
    const own = new Map(s.CATEGORY.map(c => [c.id, []]));
    for (const m of s.CATMAP ?? []) for (const cid of m.categoryIds) own.get(cid)?.push(m.funcId);
    cats = s.CATEGORY.map((c, i) => ({ id: String(c.id), name: c.name, parent: c.parent ? String(c.parent) : null, order: i, commandIds: own.get(c.id) }));
  } else if (categoriesFile && fs.existsSync(categoriesFile)) {
    cats = JSON.parse(fs.readFileSync(categoriesFile, 'utf8')).categories;
  }
  if (cats) {
    const byId = new Map(cats.map(c => [c.id, { id: c.id, name: c.name, parent: c.parent, order: c.order, own: c.commandIds, children: [] }]));
    for (const c of byId.values()) {
      for (const id of c.own) (categoriesOfFn.get(id) ?? categoriesOfFn.set(id, []).get(id)).push(c.id);
      if (c.parent && byId.has(c.parent)) byId.get(c.parent).children.push(c); else categoryTree.push(c);
    }
    const fill = c => {
      categoryOwnIds.set(c.id, new Set(c.own));
      const set = new Set(c.own);
      for (const child of c.children) for (const id of fill(child)) set.add(id);
      categoryFnIds.set(c.id, set);
      return set;
    };
    categoryTree.forEach(fill);
    const sortTree = list => { list.sort((a, b) => a.order - b.order); list.forEach(c => sortTree(c.children)); };
    sortTree(categoryTree);
  }
  const placedIds = new Set([...categoriesOfFn.keys()]);
  const uncategorised = categoryTree.length ? functions.filter(f => !placedIds.has(f.id)) : [];
  const categoryPath = id => {                // from the top level down to this category
    const path = [];
    const find = (list, trail) => { for (const c of list) { if (c.id === id) { path.push(...trail, c); return true; } if (find(c.children, [...trail, c])) return true; } return false; };
    find(categoryTree, []);
    return path.map(c => ({ id: c.id, name: c.name }));
  };
  const countIn = set => functions.reduce((n, f) => n + (set.has(f.id) ? 1 : 0), 0);
  const categoryNodes = list => list.map(c => ({ id: c.id, name: c.name, count: countIn(categoryOwnIds.get(c.id)), total: countIn(categoryFnIds.get(c.id)), children: categoryNodes(c.children) }));
  const categories = { tree: categoryNodes(categoryTree), uncategorised: uncategorised.length, total: functions.length };
  functions.forEach(f => { f.categories = (categoriesOfFn.get(f.id) ?? []).map(categoryPath); });

  // ── namespaces ─────────────────────────────────────────────────────────────
  const nsMap = new Map();
  const nsEntry = n => nsMap.get(n) ?? nsMap.set(n, { name: n, functions: 0, constants: 0 }).get(n);
  for (const f of functions) for (const n of f.namespaces) nsEntry(n.namespace).functions++;
  for (const c of constants) if (c.namespace) nsEntry(c.namespace).constants++;
  const namespaces = [...nsMap.values()].sort((a, b) => a.name.localeCompare(b.name));

  const game = s.GAMEDATA?.[0] ?? {};
  const groups = [...new Set(functions.map(f => f.group))].sort((a, b) => a.localeCompare(b));
  const constantGroups = [...groupByName.values()].map(g => ({ ...g, count: constants.filter(c => c.group === g.name).length }));

  const meta = {
    file: path.basename(file), fileSize: size, bytesParsed: bytesRead, modified: stat.mtime.toISOString(),
    game: { id: game.id, name: game.name, directory: game.directory, engineMin: game.engineMin, engineMax: game.engineMax },
    counts: { functions: functions.length, globalFunctions: functions.filter(f => f.kind === 'global').length, objectFunctions: functions.filter(f => f.kind === 'object').length, constants: constants.length, datatypes: datatypes.length, namespaces: namespaces.length, properties: properties.length, macros: macros.length, scripts: scripts.length, wares: wares.length },
  };

  // search index: lower-cased haystack per item
  const hay = (...parts) => parts.filter(Boolean).join(' ').toLowerCase();
  const fnHay = new Map(functions.map(f => [f.id, hay(f.name, f.description, f.aliases.join(' '), f.namespaces.map(n => `${n.namespace}::${n.alias}`).join(' '))]));

  return { meta, categories, categoryFnIds, categoryOwnIds, functions, functionById, constants, constantGroups, wares, datatypes, pardefs, objectCommands, properties, macros, scripts, namespaces, groups, fnHay };
}

/** simple relevance: exact name > prefix > contains in name > contains anywhere */
export function score(q, name, haystack) {
  const n = name.toLowerCase();
  if (n === q) return 100;
  if (n.startsWith(q)) return 80;
  if (n.includes(q)) return 60;
  return haystack.includes(q) ? 20 : 0;
}
