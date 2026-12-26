// datParser.js — reads an XScript .dat data file (the file the compiler builds with --builddata).
//
// This is a port of CScriptData::loadData(). The file is a series of sections; each section has a
// header (version, count, 14 char name) followed by `count` records. The records were written from
// C++ structs, so some have padding bytes — those are skipped with r.skip().

class Reader {
  constructor(buf) { this.buf = buf; this.pos = 0; }
  get remaining() { return this.buf.length - this.pos; }
  u8()  { const v = this.buf.readUInt8(this.pos);    this.pos += 1; return v; }
  u16() { const v = this.buf.readUInt16LE(this.pos); this.pos += 2; return v; }
  i16() { const v = this.buf.readInt16LE(this.pos);  this.pos += 2; return v; }
  u32() { const v = this.buf.readUInt32LE(this.pos); this.pos += 4; return v; }
  skip(n) { this.pos += n; }
  // narrow (latin1) string of `size` chars followed by a NUL
  str(size) {
    if (size === 0) { this.pos += 1; return ''; }
    const s = this.buf.toString('latin1', this.pos, this.pos + size);
    this.pos += size + 1;
    return s;
  }
  // fixed width NUL padded field
  fixed(len) {
    const sl = this.buf.subarray(this.pos, this.pos + len);
    this.pos += len;
    const end = sl.indexOf(0);
    return sl.subarray(0, end < 0 ? len : end).toString('latin1');
  }
  // `count` UTF-16 characters, no terminator
  wstr(count) {
    const s = this.buf.toString('utf16le', this.pos, this.pos + count * 2);
    this.pos += count * 2;
    return s;
  }
}

function readHeader(r) {
  if (r.remaining < 18) return null;
  const version = r.i16();
  const count = r.i16() >>> 0;
  const name = r.fixed(14);
  return { version, count, name };
}

const readers = {
  GAMEDATA(r) {
    const engineMin = r.u16(), engineMax = r.u16(), texts = r.u16(), language = r.u16();
    const idSize = r.u16(), nameSize = r.u16(), dirSize = r.u16();   // same order as GameDataFileData
    for (let i = 0; i < texts; i++) r.u16();
    const id = r.str(idSize), directory = r.str(dirSize), name = r.str(nameSize);   // strings follow in id, dir, name order
    return { engineMin, engineMax, language, id, directory, name };
  },
  DATATYPE(r) {
    const id = r.u32(), isObject = r.u8() !== 0; r.skip(1);
    const idSize = r.u16(), nameSize = r.u16(), descSize = r.u16(), prefixSize = r.u16(); r.skip(2);
    return { id, isObject, code: r.str(idSize), name: r.str(nameSize), description: r.str(descSize), prefix: r.str(prefixSize) };
  },
  PARDEF(r) {
    const id = r.u32(), flags = r.u32();
    const idSize = r.u16(), nameSize = r.u16(), descSize = r.u16(), dtCount = r.u16();
    const code = r.str(idSize), name = r.str(nameSize), description = r.str(descSize);
    const datatypes = [];
    for (let k = 0; k < dtCount; k++) datatypes.push(r.u32());
    return { id, flags, code, name, description, datatypes };
  },
  WARES(r) {
    const id = r.u32(), idSize = r.u16(), nameSize = r.u16(), descSize = r.u16(); r.skip(2);
    return { id, code: r.str(idSize), name: r.str(nameSize), description: r.str(descSize) };
  },
  RACES(r) {
    const codeSize = r.u16(), descSize = r.u16(), nameSize = r.u16(), id = r.u16();
    return { id, code: r.str(codeSize), name: r.str(nameSize), description: r.str(descSize) };
  },
  CONSTGROUP(r) {
    const idSize = r.u16(), descSize = r.u16();
    return { name: r.str(idSize), description: r.str(descSize) };
  },
  CONSTANTNS(r) {
    const idSize = r.u16(), entries = r.u16();
    const namespace = r.str(idSize);
    const constants = [];
    for (let i = 0; i < entries; i++) constants.push(readConstant(r));
    return { namespace, constants };
  },
  CONSTANTS(r) { return readConstant(r); },
  OBJCMDS(r) {
    const datatypeId = r.u32(), entries = r.u16(), nameSize = r.u16(), descSize = r.u16(); r.skip(2);
    const name = r.str(nameSize), description = r.str(descSize);
    const commands = [];
    for (let i = 0; i < entries; i++) {
      const num = r.u32(), idSize = r.u16(), nSize = r.u16(), dSize = r.u16(), sSize = r.u16();
      const code = r.str(idSize), cname = r.str(nSize), shortName = r.str(sSize), cdesc = r.str(dSize);
      commands.push({ num, code, name: cname, shortName, description: cdesc });
    }
    return { datatypeId, name, description, commands };
  },
  GFUNC(r) { return readFunction(r); },
  OFUNC(r) { return readFunction(r); },
  GALIAS(r) { const funcId = r.u32(); return { funcId, alias: r.wstr(r.u16()) }; },
  NSFUNC(r) {
    const funcId = r.u32();
    const namespace = r.wstr(r.u16());
    const alias = r.wstr(r.u16());
    return { funcId, namespace, alias };
  },
  MACRO(r) {
    const name = r.str(r.u16());
    const argCount = r.u16(), routineCount = r.u16(), hasBlock = r.u8() !== 0;
    const args = [];
    for (let i = 0; i < argCount; i++) args.push(r.str(r.u16()));
    const routine = [];
    for (let i = 0; i < routineCount; i++) {
      const type = r.u8();
      const textSize = r.u16(), funcArgCount = r.u16();
      const text = textSize > 0 ? r.str(textSize) : '';
      const funcArgs = [];
      for (let f = 0; f < funcArgCount; f++) { const funcId = r.u32(); funcArgs.push({ funcId, argPos: r.i16() }); }
      routine.push({ type, text, funcArgs });
    }
    return { name, args, hasBlock, routine };
  },
  SCRIPTS(r, version) {
    const name = r.str(r.u16());
    const rtCount = r.u32();
    const returnTypes = [];
    for (let i = 0; i < rtCount; i++) returnTypes.push(r.u32());
    const description = version >= 3 ? r.str(r.u16()) : '';      // SCRIPTS v3: script description (#DESCRIPTION / xml)
    const scriptFlags = version >= 4 ? r.u8() : 0;                // SCRIPTS v4: bit 0 = defined by an .xs source file
    const argCount = r.u32();
    const args = [];
    for (let i = 0; i < argCount; i++) {
      const pardefId = r.u32();
      const argName = r.str(r.u16());
      const description = r.str(r.u16());
      const altCount = version >= 2 ? r.u16() : 0;   // SCRIPTS v2: extra accepted types ("Integer|String $x")
      const altPardefs = [];
      for (let k = 0; k < altCount; k++) altPardefs.push(r.u32());
      args.push({ pardefId, name: argName, description, altPardefs });
    }
    return { name, description, fromXs: (scriptFlags & 1) !== 0, returnTypes, args };
  },
  SFUNC(r) { return { id: r.u16(), funcId: r.u16() }; },
  SPECIALKEY(r) { const id = r.u16(); return { id, name: r.str(r.u16()) }; },
  OTFUNC(r) {
    const datatypeId = r.u16(), size = r.u16();
    const items = [];
    for (let i = 0; i < size; i++) { const funcId = r.u16(); items.push({ funcId, name: r.str(r.u16()) }); }
    return { datatypeId, items };
  },
  CATEGORY(r) {                                   // v4: the command menu tree, in menu order
    const id = r.u32(), parent = r.u32(), nameSize = r.u16(); r.skip(2);
    return { id, parent, name: r.str(nameSize) };
  },
  CATMAP(r) {                                     // v4: command id -> category ids it is listed in
    const funcId = r.u32(), count = r.u16(); r.skip(2);
    const categoryIds = [];
    for (let i = 0; i < count; i++) categoryIds.push(r.u32());
    return { funcId, categoryIds };
  },
  PROPERTIES(r) {
    const nameSize = r.u16(), descSize = r.u16(), getterId = r.u16(), setterId = r.u16();
    return { name: r.str(nameSize), description: r.str(descSize), getterId, setterId };
  },
  CUSTOM(r, version) {
    const entries = r.u16(); r.skip(2);
    const datatypeId = r.u32(), nameSize = r.u16(), descSize = r.u16(), isString = r.u16() !== 0; r.skip(2);
    const v2 = version >= 2;                       // v2 adds namespace fields
    const nsSize = v2 ? r.u16() : 0;
    const name = r.str(nameSize), description = r.str(descSize);
    const namespace = v2 ? r.str(nsSize) : '';
    const list = [];
    for (let i = 0; i < entries; i++) {
      const codeSize = r.u16(), dSize = r.u16(), idSize = r.u16(), intId = r.i16();
      const aliasSize = v2 ? r.u16() : 0;
      const code = r.str(codeSize), desc = r.str(dSize), strId = r.str(idSize);
      const namespaceAlias = v2 ? r.str(aliasSize) : '';
      list.push({ code, description: desc, strId, intId, namespaceAlias });
    }
    return { datatypeId, name, description, namespace, isString, entries: list };
  },
};

function readConstant(r) {
  const id = r.u32(), subtypeId = r.u32(), idSize = r.u16(), groupSize = r.u16();
  const code = r.str(idSize);
  const group = groupSize > 0 ? r.str(groupSize) : '';
  return { id, subtypeId, code, group };
}

function readFunction(r) {
  const id = r.u32(), idSize = r.u16(), descSize = r.u16(), argCount = r.u16();
  const flags = r.u8(); r.skip(1);
  const refObjCount = r.u16(), orderCount = r.u16(), exampleSize = r.u16();
  const returnArg = r.u16(), returnVarType = r.u16(), returnCount = r.u16();
  const undefinedArgs = r.u8(); r.skip(1); const commandTextSize = r.u16();
  const name = r.str(idSize), description = r.str(descSize), example = r.str(exampleSize);
  const order = [];
  for (let i = 0; i < orderCount; i++) { const sz = r.u16(); if (sz > 0) order.push(r.str(sz)); }
  const refObjTypeIds = [];
  for (let i = 0; i < refObjCount; i++) refObjTypeIds.push(r.u32());
  const returnTypeIds = [];
  for (let i = 0; i < returnCount; i++) returnTypeIds.push(r.u32());
  const args = [];
  for (let i = 0; i < argCount; i++) {
    const pardefId = r.u32(), dSize = r.u16(), gSize = r.u16(), aflags = r.u16(); r.skip(2); // struct padding
    const desc = r.str(dSize);
    const constGroup = gSize > 0 ? r.str(gSize) : '';
    args.push({ pardefId, description: desc, constGroup, scriptCheck: (aflags & 1) !== 0 });
  }
  const commandText = commandTextSize > 0 ? r.str(commandTextSize) : '';
  if (process.env.TRACE2) console.error(id, name, args.length, order.length, refObjCount, returnCount, commandTextSize, r.pos);
  return {
    id, name, description, example,
    allowNull: (flags & 1) !== 0, allowNullObject: (flags & 2) !== 0,
    undefinedArgs, commandText, returnArg, returnVarType, order, refObjTypeIds, returnTypeIds, args,
  };
}

/** Parse a .dat file buffer into raw sections: { GFUNC: [...], DATATYPE: [...], ... } */
export function parseSections(buf) {
  const r = new Reader(buf);
  const root = readHeader(r);
  if (!root || root.name !== 'XSCRIPTDATA') throw new Error(`Not an XSCRIPTDATA file (header '${root ? root.name : '?'}')`);
  const out = {};
  for (let i = 0; i < root.count; i++) {
    const hdr = readHeader(r);
    if (!hdr) break;
    if (process.env.TRACE) console.error(hdr.name, hdr.version, hdr.count, r.pos);
    const fn = readers[hdr.name];
    if (!fn) throw new Error(`Unknown section '${hdr.name}' at offset ${r.pos}`);
    const list = (out[hdr.name] ??= []);
    for (let j = 0; j < hdr.count; j++) list.push(fn(r, hdr.version));
  }
  return { sections: out, bytesRead: r.pos, size: buf.length };
}
