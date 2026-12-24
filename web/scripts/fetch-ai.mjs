// Сваля моделите за превода и гласа в public/ai (npm run fetch-ai).
//
// Моделите са ~150 MB и не са в git - затова има скрипт. Всеки файл се
// проверява по SHA-256: ако някой подмени файла при източника, скриптът
// спира, вместо да сложи непознат файл в приложението.
//
// Какво се сваля и под какъв лиценз:
//  - преводач английски -> български: Firefox Translations (Mozilla), MPL 2.0;
//  - български глас "Dimitar": Piper, записи CC0;
//  - английски глас "Cori": Piper, записи CC BY 4.0 (Hi-Fi TTS, NVIDIA).
// Програмите, които ги изпълняват (WebAssembly), идват от npm пакетите.
import { createHash } from 'node:crypto'
import { copyFile, mkdir, readFile, writeFile } from 'node:fs/promises'
import { dirname, join } from 'node:path'
import { fileURLToPath } from 'node:url'

const root = join(dirname(fileURLToPath(import.meta.url)), '..')
const out = join(root, 'public', 'ai')

const MOZILLA =
  'https://storage.googleapis.com/moz-fx-translations-data--303e-prod-translations-data/models/en-bg/retrain_hr_eAF9fkYRScmBmvvfdT4XWw/exported/'
// Точна версия (commit), а не "main" - за да се сваля винаги едно и също.
const PIPER = 'https://huggingface.co/rhasspy/piper-voices/resolve/97f2183611472245675bc257b5849a85ad0e853e/'

const downloads = [
  [MOZILLA + 'model.enbg.intgemm.alphas.bin.gz', 'en-bg/model.bin.gz', 'ae4b41190c7a0ff662fcda88a2c22fb2f0e09a8f9f5bc28632b23236e1d3ac0b'],
  [MOZILLA + 'lex.50.50.enbg.s2t.bin.gz', 'en-bg/lex.bin.gz', '622efe6dd21c6b142d87457be6d045fb18625b14dedc0ce7e875fe9ee3d5d05c'],
  [MOZILLA + 'vocab.enbg.spm.gz', 'en-bg/vocab.spm.gz', '6647c72913621a7edbf04923573a7967092f29d3f3b35f570b7edd076e2437c2'],
  [PIPER + 'bg/bg_BG/dimitar/medium/bg_BG-dimitar-medium.onnx', 'voices/bg.onnx', '2305bc55def71c799fbfc866d15415f57a3465097b7bf9be41a14a26574ad6f3'],
  [PIPER + 'bg/bg_BG/dimitar/medium/bg_BG-dimitar-medium.onnx.json', 'voices/bg.json', '5e604812cfc68864643ae2b76bdfaea24142afb21f1830f099f2362a3280d514'],
  [PIPER + 'en/en_GB/cori/medium/en_GB-cori-medium.onnx', 'voices/en.onnx', '2e0a55e140de672aa19b182602b407607bd2e6c35fc6020c0b1516053c02e995'],
  [PIPER + 'en/en_GB/cori/medium/en_GB-cori-medium.onnx.json', 'voices/en.json', '7204f5ead17759278419129290e51ebb414f09f7ac6cd0e567532592956bbbac'],
]

const copies = [
  ['@browsermt/bergamot-translator/worker/translator-worker.js', 'runtime/translator-worker.js'],
  ['@browsermt/bergamot-translator/worker/bergamot-translator-worker.js', 'runtime/bergamot-translator-worker.js'],
  ['@browsermt/bergamot-translator/worker/bergamot-translator-worker.wasm', 'runtime/bergamot-translator-worker.wasm'],
  ['@diffusionstudio/piper-wasm/build/piper_phonemize.js', 'runtime/piper_phonemize.js'],
  ['@diffusionstudio/piper-wasm/build/piper_phonemize.wasm', 'runtime/piper_phonemize.wasm'],
  ['@diffusionstudio/piper-wasm/build/piper_phonemize.data', 'runtime/piper_phonemize.data'],
  ['onnxruntime-web/dist/ort.wasm.min.js', 'runtime/ort.wasm.min.js'],
  ['onnxruntime-web/dist/ort-wasm-simd-threaded.mjs', 'runtime/ort-wasm-simd-threaded.mjs'],
  ['onnxruntime-web/dist/ort-wasm-simd-threaded.wasm', 'runtime/ort-wasm-simd-threaded.wasm'],
]

const sha256 = (data) => createHash('sha256').update(data).digest('hex')

for (const [url, name, expected] of downloads) {
  const target = join(out, name)
  await mkdir(dirname(target), { recursive: true })
  let data = await readFile(target).catch(() => null)
  if (data && sha256(data) === expected) {
    console.log(`има го   ${name}`)
    continue
  }
  const response = await fetch(url)
  if (!response.ok) throw new Error(`${url}: HTTP ${response.status}`)
  data = Buffer.from(await response.arrayBuffer())
  const actual = sha256(data)
  if (actual !== expected) throw new Error(`${name}: SHA-256 е ${actual}, а се очаква ${expected}`)
  await writeFile(target, data)
  console.log(`свалено  ${name}  ${(data.length / 1e6).toFixed(1)} MB`)
}
for (const [from, name] of copies) {
  const target = join(out, name)
  await mkdir(dirname(target), { recursive: true })
  await copyFile(join(root, 'node_modules', from), target)
}
console.log(`Готово: ${out}`)
