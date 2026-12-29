// Optional release tool for the MIT-licensed StemSplit HTDemucs 6S ONNX
// export. It preserves all learned layers byte for byte. Only the generic
// convolution and scatter based STFT/ISTFT wrappers are replaced by native FFTs.
// The shipped studio only needs the resulting ONNX file and native runtime.
import { readFileSync, writeFileSync } from 'node:fs'
import { createHash } from 'node:crypto'
const [, , source, output] = process.argv
if (!source || !output || source === output) throw Error('prepare-model.mjs input.onnx output.onnx')
const file = readFileSync(source)
const sha = data => createHash('sha256').update(data).digest('hex')
if (sha(file) !== '7ce55792e2231c93fbf92de95f5fd5b3a5e6c89f7db690dfd693e8f1dce56869')
  throw Error('Expected the original htdemucs_6s_fp16weights.onnx export from StemSplitio')

function message(buffer) {
  let pos = 0
  const fields = []
  function number() {
    let n = 0, factor = 1, byte
    do {
      byte = buffer[pos++]
      n += (byte & 127) * factor
      factor *= 128
    } while (byte & 128)
    return n
  }
  while (pos < buffer.length) {
    const start = pos, code = number(), key = code >> 3, wire = code & 7
    let value
    if (wire === 0) value = number()
    else {
      const n = wire === 2 ? number() : wire === 5 ? 4 : wire === 1 ? 8 : -1
      if (n < 0 || pos+n > buffer.length) throw Error('Invalid protobuf field')
      value = buffer.subarray(pos,pos+n)
      pos += n
    }
    fields.push({key, value, bytes: buffer.subarray(start,pos)})
  }
  return fields
}
function varint(n) {
  const b = []
  while(n >= 128) { b.push((n & 127) | 128); n = Math.floor(n / 128) }
  b.push(n)
  return Buffer.from(b)
}
const join = (...data) => Buffer.concat(data)
const int = (key,n) => join(varint(key*8),varint(n))
const field = (key,bytes) => join(varint(key*8+2),varint(bytes.length),bytes)
const named = (key,name) => field(key,Buffer.from(name))
const values = (parts,key) => parts.filter(x=>x.key===key).map(x=>x.value)
const nameOf = (parts,key) => values(parts,key)[0].toString()
function tensor(type,name,dimensions) {
  const shape=join(...dimensions.map(n=>field(1,int(1,n))))
  const spec=join(int(1,1),field(2,shape))
  return field(type,join(named(1,name),field(2,field(1,spec))))
}
const model = message(file), graph = message(values(model,7)[0])
const boundary = '/Reshape_2_output_0'
const sources = new Set(['mix',boundary])
const nodes = new Map(), keep = new Set(), used = new Set()
for (const part of graph) if(part.key===1) {
  const node=message(part.value)
  for(const key of values(node,2)) nodes.set(key.toString(),{part,node})
}
function visit(name) {
  if(!name || sources.has(name) || used.has(name))return
  used.add(name)
  const producer = nodes.get(name)
  if(!producer)return
  keep.add(producer.part)
  for(const input of values(producer.node,1))visit(input.toString())
}
visit('/Add_3_output_0')
visit('/Add_4_output_0')
const params=graph.filter(x=>x.key===5 && used.has(nameOf(message(x.value),8)))
// Run attention independently for each head. Splitting along the batch
// dimension does not change attention weights or the softmax dimension.
const op = (type,id,ins,outs,attributes=[])=>field(1,join(
  ...ins.map(x=>named(1,x)), ...outs.map(x=>named(2,x)),
  named(3,id),named(4,type),...attributes))
const axis = value=>field(5,join(named(1,'axis'),int(3,value),int(20,2)))
const replacements=new Map()
for(const x of keep){
  const y=message(x.value)
  if(nameOf(y,4)!=='Softmax')continue
  const prefix=nameOf(y,2).split('Softmax')[0]
  const producer = nodes.get(nameOf(y,1))
  const scores = nameOf(producer.node,2)
  const soft = nameOf(y,2)
  const next=graph.find(x=>x.key==1&&values(message(x.value),1).some(v=>v.toString()===soft))
  const mix=message(next.value)
  const inputs=[...values(producer.node,1).map(String),values(mix,1)[1].toString()]
  const ids = Array.from({length:8},(_,i)=>prefix+'h'+i)
  const heads=ids.flatMap(id=>[
    op('MatMul',id+'_a',[id+'q',id+'k'],[id+'s']),
    op('Softmax',id+'_b',[id+'s'],[id+'a'],[axis(2)]),
    op('MatMul',id+'_c',[id+'a',id+'v'],[id+'o'])])
  const split=['q','k','v'].map((tag,i)=>op('Split',prefix+'split_'+tag,[inputs[i]],ids.map(id=>id+tag),[axis(0)]))
  const concat=op('Concat',prefix+'join',ids.map(id=>id+'o'),[nameOf(mix,2)],[axis(0)])
  replacements.set(producer.part,Buffer.alloc(0))
  replacements.set(x,Buffer.alloc(0))
  replacements.set(next,join(...split,...heads,concat))
}
const optimized = join(
  ...graph.filter(x=>keep.has(x)).map(x=>replacements.get(x)??x.bytes),
  named(2,'HTDemucs6S_MasterLab'),
  ...params.map(x=>x.bytes),
  tensor(11,'mix',[1,2,343980]),
  tensor(11,boundary,[1,4,2048,336]),
  tensor(12,'/Add_3_output_0',[1,6,4,2048,336]),
  tensor(12,'/Add_4_output_0',[1,6,2,343980])
)
const result = join(...model.map(x=>x.key===7?field(7,optimized):x.bytes))
console.log(keep.size,'nodes,',result.length,'bytes, SHA-256',sha(result))
writeFileSync(output,result)
