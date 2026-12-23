// Quick check that the parser reads the whole data file and the model looks sensible.
import path from 'path'; import { fileURLToPath } from 'url'; import assert from 'assert';
import { loadDatabase } from './db.js';
const file = process.argv[2] || path.join(path.dirname(fileURLToPath(import.meta.url)), '..', 'data', 'default_data.dat');
const db = loadDatabase(file);
assert.equal(db.meta.bytesParsed, db.meta.fileSize, 'parser must consume the whole file');
assert(db.functions.length > 1000, 'expected >1000 functions');
assert(db.functions.every(f => f.name), 'every function has a name');
console.log(db.meta.counts);
const f = db.functions.find(x => x.name === 'abbrevAdd'); console.log(f.signature, '|', f.description.slice(0,60));
console.log('OK');
