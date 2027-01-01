// Makes trees with TreeGen Studio's library (MIT, https://github.com/SamG-Coder/ProcThreeTree) and saves them for Kiln.
// usage: node treegen.mjs <output folder>, in a folder where threejs-tree-gen and three are installed
import { mkdirSync, writeFileSync } from 'node:fs'
import { deflateSync, crc32 } from 'node:zlib'
import { createRequire } from 'node:module'
import { pathToFileURL } from 'node:url'

const from = createRequire(process.cwd() + '/')
const { createTree, createMeshLOD } = await import(pathToFileURL(from.resolve('threejs-tree-gen')))
const out = process.argv[2]
for (const folder of ['meshes', 'textures']) mkdirSync(`${out}/${folder}`, { recursive: true })

// The same five trees as those of Sculta in trees.py: name, species, height, seed
const TREES = [
  ['spruce_a', 'Norway Spruce', 20, 11],
  ['spruce_b', 'Norway Spruce', 14, 27],
  ['spruce_c', 'Norway Spruce', 6, 5],
  ['birch_a', 'Silver Birch', 13, 8],
  ['birch_b', 'Silver Birch', 10.5, 31],
]
// How much of the triangles each level keeps
const LEVELS = { near: 0.3, mid: 0.028 }
const SHADES = 32 // must match leaf.glsl

function png(path, { width, height, data }) {
  const block = (kind, body) => {
    const head = Buffer.from(kind)
    const size = Buffer.alloc(4), sum = Buffer.alloc(4)
    size.writeUInt32BE(body.length)
    sum.writeUInt32BE(crc32(Buffer.concat([head, body])) >>> 0)
    return Buffer.concat([size, head, body, sum])
  }
  const rows = Buffer.alloc((width * 4 + 1) * height)
  for (let y = 0; y < height; y++) Buffer.from(data.buffer, data.byteOffset + y * width * 4, width * 4).copy(rows, y * (width * 4 + 1) + 1)
  const head = Buffer.alloc(13)
  head.writeUInt32BE(width, 0)
  head.writeUInt32BE(height, 4)
  head.set([8, 6, 0, 0, 0], 8)
  writeFileSync(path, Buffer.concat([Buffer.from('89504e470d0a1a0a', 'hex'), block('IHDR', head), block('IDAT', deflateSync(rows)), block('IEND', Buffer.alloc(0))]))
}

// Kiln does not read the colors of vertices. Leaves have one shade each, which goes into the whole part of u.
// The images repeat, so that changes nothing else
function shaded(geometry) {
  const uv = geometry.attributes.uv.array.slice(), color = geometry.attributes.color.array, index = geometry.index.array
  const parent = Uint32Array.from({ length: uv.length / 2 }, (_, i) => i)
  const find = (i) => { while (parent[i] !== i) i = parent[i] = parent[parent[i]]; return i }
  for (let i = 0; i < index.length; i += 3) for (const k of [1, 2]) parent[find(index[i + k])] = find(index[i])
  const sum = new Float64Array(parent.length), count = new Uint32Array(parent.length)
  for (let i = 0; i < parent.length; i++) { const r = find(i); sum[r] += color[i * 3] * 0.2126 + color[i * 3 + 1] * 0.7152 + color[i * 3 + 2] * 0.0722; count[r]++ }
  for (let i = 0; i < parent.length; i++) {
    const r = find(i)
    uv[i * 2] = Math.min(0.999, Math.max(0.001, uv[i * 2])) + Math.min(SHADES * 2 - 1, Math.round(sum[r] / count[r] * SHADES))
  }
  return uv
}

function glb(path, geometry, uv) {
  const { position, normal } = geometry.attributes
  const parts = [[new Float32Array(position.array), 5126, 'VEC3'], [new Float32Array(normal.array), 5126, 'VEC3'], [new Float32Array(uv), 5126, 'VEC2'], [new Uint32Array(geometry.index.array), 5125, 'SCALAR']]
  const views = [], accessors = [], blocks = []
  let at = 0
  for (const [data, componentType, type] of parts) {
    views.push({ buffer: 0, byteOffset: at, byteLength: data.byteLength })
    accessors.push({ bufferView: views.length - 1, componentType, count: data.length / { VEC3: 3, VEC2: 2, SCALAR: 1 }[type], type })
    blocks.push(Buffer.from(data.buffer, data.byteOffset, data.byteLength))
    at += data.byteLength
  }
  geometry.computeBoundingBox()
  Object.assign(accessors[0], { min: geometry.boundingBox.min.toArray(), max: geometry.boundingBox.max.toArray() })
  let head = Buffer.from(JSON.stringify({
    asset: { version: '2.0', generator: 'benchmarks/tree_road/treegen.mjs, from a tree of TreeGen Studio' }, scene: 0, scenes: [{ nodes: [0] }], nodes: [{ mesh: 0 }],
    meshes: [{ primitives: [{ attributes: { POSITION: 0, NORMAL: 1, TEXCOORD_0: 2 }, indices: 3 }] }], accessors, bufferViews: views, buffers: [{ byteLength: at }],
  }))
  head = Buffer.concat([head, Buffer.alloc((4 - head.length % 4) % 4, ' ')])
  const top = Buffer.alloc(20), middle = Buffer.alloc(8)
  top.write('glTF')
  top.writeUInt32LE(2, 4)
  top.writeUInt32LE(28 + head.length + at, 8)
  top.writeUInt32LE(head.length, 12)
  top.write('JSON', 16)
  middle.writeUInt32LE(at)
  middle.write('BIN\0', 4)
  writeFileSync(path, Buffer.concat([top, head, middle, ...blocks]))
}

const painted = new Set()
for (const [name, species, height, seed] of TREES) {
  const tree = createTree({ species, height, seed, resolution: 2048 })
  // The same tree with every leaf and needle as a shape of its own, for a camera that is among its branches
  const close = createTree({ species, height, seed, detail: 'closeup', resolution: 2048 })
  const kind = name.split('_')[0]
  if (!painted.has(kind)) {
    painted.add(kind)
    // The images for leaves with a shape of their own are laid out differently
    for (const [maps, part, file_] of [[tree.maps, 'bark', 'bark'], [tree.maps, 'leaf', 'leaf'], [close.maps, 'leaf', 'leaf_close']])
      for (const [map, file] of [['albedo', 'color'], ['normal', 'normal'], ['orm', 'rough']]) png(`${out}/textures/treegen_${kind}_${file_}_${file}.png`, maps[part][map].image)
  }
  const counts = []
  for (const [level, share] of [['close'], ...Object.entries(LEVELS)]) {
    const less = share ? createMeshLOD(tree, share) : close
    const [bark, leaf] = less.children.map((mesh) => mesh.geometry)
    glb(`${out}/meshes/treegen_${name}_${level}.glb`, bark, bark.attributes.uv.array)
    glb(`${out}/meshes/treegen_${name}_${level}_leaf.glb`, leaf, shaded(leaf))
    counts.push(`${level} ${bark.index.count / 3} + ${leaf.index.count / 3}`)
  }
  console.log(`treegen_${name}: ${tree.stats.triangles} triangles, kept ${counts.join(', ')}`)
}
