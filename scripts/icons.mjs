// Generate the multi-size app icon and toolbar icons with Node's built-ins.
import { writeFileSync } from "node:fs";
import { crc32, deflateSync } from "node:zlib";
import { fileURLToPath } from "node:url";
import { chdir } from "node:process";
chdir(fileURLToPath(new URL("..", import.meta.url)));

const ink = [37, 33, 30];
const yellow = [255, 209, 69];
function color(x, y) {
  // Rounded speech bubble with a short tail.
  const shape = Math.hypot(Math.max(0, Math.abs(x - 32) - 12),
    Math.max(0, Math.abs(y - 29) - 8)) - 18;
  const tail = Math.max(15 - x, y + 0.64 * (x - 15) - 62, x - 33, 35 - y);
  const border = Math.min(shape, tail);
  if (border > 0) return null;
  if (border > -3.2) return ink;
  if (Math.hypot(Math.abs(x - 32) - 11, Math.max(0, Math.abs(y - 26) - 2)) < 3.3)
    return ink;
  if (y > 33 && Math.abs(x - 32) < 8 && Math.abs(Math.hypot(x - 32, y - 31) - 8) < 1.95)
    return ink;
  return yellow;
}

function u32(n) {
  const buf = Buffer.alloc(4);
  buf.writeUInt32BE(n);
  return buf;
}
function chunk(name, data) {
  const body = Buffer.concat([Buffer.from(name), data]);
  return Buffer.concat([u32(data.length), body, u32(crc32(body))]);
}
function render(size) {
  const raw = Buffer.alloc(size * (size * 4 + 1));
  let p = 0;
  for (let y = 0; y < size; y++) {
    p++;
    for (let x = 0; x < size; x++) {
      let r = 0, g = 0, b = 0, a = 0;
      for (let i = 0; i < 8; i++) for (let j = 0; j < 8; j++) {
        const sample = color((x + (i + 0.5)/8)*64/size, (y + (j + 0.5)/8)*64/size);
        if (sample) { r += sample[0]; g += sample[1]; b += sample[2]; a++; }
      }
      raw[p++] = Math.round(r/(a || 1));
      raw[p++] = Math.round(g/(a || 1));
      raw[p++] = Math.round(b/(a || 1));
      raw[p++] = Math.round(255*a/64);
    }
  }
  return Buffer.concat([Buffer.from("89504e470d0a1a0a", "hex"),
    chunk("IHDR", Buffer.concat([u32(size), u32(size), Buffer.from([8,6,0,0,0])])),
    chunk("IDAT", deflateSync(raw)), chunk("IEND", Buffer.alloc(0))]);
}
const sizes = [16, 20, 24, 32, 48, 64, 128, 256];
const header = Buffer.alloc(6 + sizes.length * 16);
header[2] = 1;
header[4] = sizes.length;
let offset = header.length;
const images = sizes.map((size, index) => {
  const png = render(size);
  if ([16,32,48,128].includes(size)) writeFileSync(`extension/icons/${size}.png`, png);
  const pos = 6 + index * 16;
  header[pos] = header[pos+1] = size % 256;
  header[pos+4] = 1;
  header[pos+6] = 32;
  header.writeUInt32LE(png.length, pos+8);
  header.writeUInt32LE(offset, pos+12);
  offset += png.length;
  return png;
});
writeFileSync("resources/app.ico", Buffer.concat([header, ...images]));
