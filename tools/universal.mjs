// Make a pair of thin, little-endian Mach-O binaries into one universal binary.
import { readFileSync, writeFileSync, chmodSync } from 'node:fs'
const [, , x86, arm, output] = process.argv
const parts = [x86, arm].map(f => readFileSync(f))
const round = value => Math.ceil(value / 16384) * 16384
let offset = round(48)
const header = Buffer.alloc(48)
header.writeUInt32BE(0xcafebabe)
header.writeUInt32BE(2, 4)
const result = []
for (const [i, data] of parts.entries()) {
  const pos = 8 + 20 * i
  if (data.readUInt32LE(0) !== 0xfeedfacf || data.readUInt32LE(4) !== [0x1000007, 0x100000c][i])
    throw new Error('Expected x86_64 and arm64 Mach-O slices')
  for (const [j, field] of [data.readUInt32LE(4), data.readUInt32LE(8), offset, data.length, 14].entries()) {
    header.writeUInt32BE(field, pos + j * 4)
  }
  result.push([data, offset])
  offset += round(data.length)
}
const joined = Buffer.alloc(result[1][1] + parts[1].length)
header.copy(joined)
for (const [bytes, position] of result) bytes.copy(joined, position)
writeFileSync(output, joined)
chmodSync(output, 0o755)
