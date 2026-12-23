// Added to TizenTube by tools/build-tizentube.sh. Its QR codes were GIF images,
// which Cobalt does not show; this makes a PNG with two colors, not compressed.
import qrcode from 'qrcode-npm';

const CELL = 8;  // Pixels for each square, and around the code four squares.

function bytes32(n) { return String.fromCharCode(n >>> 24, n >>> 16 & 255, n >>> 8 & 255, n & 255); }

function chunk(name, data) {
  let crc = -1;
  const text = name + data;
  for (let i = 0; i < text.length; i++) {
    crc ^= text.charCodeAt(i);
    for (let bit = 0; bit < 8; bit++) crc = crc >>> 1 ^ (crc & 1 ? 0xedb88320 : 0);
  }
  return bytes32(data.length) + text + bytes32(~crc);
}

export default function qrImage(link) {
  const qr = qrcode.qrcode(6, 'H');
  qr.addData(link);
  qr.make();
  const count = qr.getModuleCount(), size = (count + 8) * CELL;
  let pixels = '';
  for (let row = -4; row < count + 4; row++) {
    let line = '\0';  // No filter. Then one byte for the 8 pixels of each square.
    for (let column = -4; column < count + 4; column++) {
      const inside = row >= 0 && row < count && column >= 0 && column < count;
      line += inside && qr.isDark(row, column) ? '\0' : '\xff';
    }
    for (let i = 0; i < CELL; i++) pixels += line;
  }
  let a = 1, b = 0;
  for (let i = 0; i < pixels.length; i++) {
    a = (a + pixels.charCodeAt(i)) % 65521;
    b = (b + a) % 65521;
  }
  // One stored block, so at most 65535 bytes; these codes are about 21000.
  const length = pixels.length, other = ~length & 65535;
  const stored = '\x78\x01\x01' + String.fromCharCode(length & 255, length >> 8, other & 255, other >> 8) + pixels + bytes32((b << 16 | a) >>> 0);
  return 'data:image/png;base64,' + btoa('\x89PNG\r\n\x1a\n' +
    chunk('IHDR', bytes32(size) + bytes32(size) + '\x01\0\0\0\0') + chunk('IDAT', stored) + chunk('IEND', ''));
}
