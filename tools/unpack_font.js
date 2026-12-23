// unpack_font.js IN.woff2 OUT: turns a WOFF2 font into a TTF, OTF or TTC file.
// Cobalt unpacks all of a WOFF2 font to look for one character, which takes
// long for the largest ones, but reads only the parts it needs of the others.
// Not for fonts with TrueType outlines, which WOFF2 rearranges.
// Format: https://www.w3.org/TR/WOFF2/
const fs = require('fs'), zlib = require('zlib');
const [source, target] = process.argv.slice(2), file = fs.readFileSync(source);
const TAGS = ('cmap head hhea hmtx maxp name OS/2 post cvt fpgm glyf loca prep CFF VORG EBDT EBLC gasp hdmx kern LTSH PCLT VDMX vhea vmtx ' +
  'BASE GDEF GPOS GSUB EBSC JSTF MATH CBDT CBLC COLR CPAL SVG sbix acnt avar bdat bloc bsln cvar fdsc feat fmtx fvar gvar hsty just ' +
  'lcar mort morx opbd prop trak Zapf Silf Glat Gloc Feat Sill').split(' ').map((tag) => tag.padEnd(4));
let at = 48;
function fail(why) { console.error(`${source}: ${why}`); process.exit(1); }
function u32() { at += 4; return file.readUInt32BE(at - 4); }
function base128() {
  for (let value = 0, i = 0; i < 5; i++) {
    const byte = file[at++];
    value = value * 128 + (byte & 127);
    if (byte < 128) return value;
  }
  fail('bad number');
}
function short255() {
  const code = file[at++];
  if (code === 253) { at += 2; return file.readUInt16BE(at - 2); }
  if (code === 254) return file[at++] + 506;
  if (code === 255) return file[at++] + 253;
  return code;
}

if (file.toString('latin1', 0, 4) !== 'wOF2') fail('not WOFF2');
const flavor = file.readUInt32BE(4), collection = file.toString('latin1', 4, 8) === 'ttcf', tables = [];
for (let i = file.readUInt16BE(12), start = 0; i > 0; i--) {
  const flags = file[at++];
  if ((flags & 63) === 63) at += 4;
  const tag = (flags & 63) === 63 ? file.toString('latin1', at - 4, at) : TAGS[flags & 63], length = base128();
  if (flags >> 6 !== (tag === 'glyf' || tag === 'loca' ? 3 : 0)) fail(`table ${tag} is rearranged`);
  tables.push({tag, length, start});
  start += length;
}
let fonts = [{flavor, tables}];
if (collection) {
  u32();
  fonts = Array.from({length: short255()}, () => {
    const count = short255(), font = {flavor: u32()};
    font.tables = Array.from({length: count}, () => tables[short255()]);
    return font;
  });
}
const data = zlib.brotliDecompressSync(file.subarray(at, at + file.readUInt32BE(20)));
const last = tables[tables.length - 1];
if (data.length !== last.start + last.length) fail('wrong size');

let size = collection ? 12 + 4 * fonts.length : 0;
for (const font of fonts) { font.offset = size; size += 12 + 16 * font.tables.length; }
for (const table of tables) { table.offset = size; size += (table.length + 3) & ~3; }
const out = Buffer.alloc(size);
for (const table of tables) {
  data.copy(out, table.offset, table.start, table.start + table.length);
  table.sum = 0;
  for (let i = 0; i < table.length; i += 4) table.sum = (table.sum + out.readUInt32BE(table.offset + i)) >>> 0;
}
if (collection) {
  out.write('ttcf', 'latin1');
  out.writeUInt32BE(0x10000, 4);
  out.writeUInt32BE(fonts.length, 8);
}
fonts.forEach((font, i) => {
  if (collection) out.writeUInt32BE(font.offset, 12 + 4 * i);
  const count = font.tables.length, power = Math.floor(Math.log2(count));
  out.writeUInt32BE(font.flavor, font.offset);
  [count, 16 << power, power, 16 * count - (16 << power)].forEach((n, j) => out.writeUInt16BE(n, font.offset + 4 + 2 * j));
  font.tables.sort((a, b) => a.tag < b.tag ? -1 : 1).forEach((table, j) => {
    const entry = font.offset + 12 + 16 * j;
    out.write(table.tag, entry, 'latin1');
    [table.sum, table.offset, table.length].forEach((n, k) => out.writeUInt32BE(n, entry + 4 + 4 * k));
  });
});
fs.writeFileSync(target, out);
