// Нишка на ИИ гласа. Две стъпки за всяко изречение:
//  1) espeak-ng: букви -> фонеми ("нощ" -> n ˈɔ ʃ t). Знае ударенията и
//     чете числа и дати с думи;
//  2) Piper: невронна мрежа (ONNX), която превръща фонемите в звук.
//
// Обикновен (не модулен) worker, защото библиотеките се зареждат с
// importScripts. Файловете идват готови от lib/speech.ts.
importScripts('/ai/runtime/ort.wasm.min.js', '/ai/runtime/piper_phonemize.js')

let phonemizer = null
let output = []
const voices = {}

async function load({ lang, ortWasm, piperWasm, piperData, model, config }) {
  if (!phonemizer) {
    // Повече нишки изискват заглавия COOP/COEP, които биха счупили входа с Google.
    ort.env.wasm.numThreads = 1
    ort.env.wasm.wasmPaths = '/ai/runtime/'
    ort.env.wasm.wasmBinary = ortWasm
    phonemizer = await createPiperPhonemize({
      wasmBinary: piperWasm,
      getPreloadedPackage: () => piperData,
      print: (line) => output.push(line),
      printErr: () => {},
    })
  }
  voices[lang] = {
    config,
    clusters: new Set((config.vowel_clusters ?? []).map((c) => c.join(''))),
    session: await ort.InferenceSession.create(new Uint8Array(model)),
  }
}

// Английски термин в българско изречение ("Internet of Things") идва с
// английски звуци, които българският глас никога не е чувал при обучението
// и ги изговаря неразбираемо. Заменяме ги с най-близките български - както
// би ги казал българин.
const CLOSEST = {
  ɪ: 'i', ʊ: 'u', ɛ: 'e', æ: 'e', ɔ: 'o', ɒ: 'o', ɑ: 'a', ʌ: 'ɐ', ɜ: 'ə', ɚ: 'ər', ᵻ: 'i', y: 'u',
  θ: 't', ð: 'd', ŋ: 'n', w: 'u', ɹ: 'r', ɾ: 'r', h: 'x', ɬ: 'l', ʔ: '', '̩': '',
}

function phonemeIds(text, voice) {
  const { config, clusters } = voice
  output = []
  phonemizer.callMain(['-l', config.espeak.voice, '--input', JSON.stringify([{ text }]), '--espeak_data', '/espeak-ng-data'])
  // При чужди думи espeak вмъква бележка за езика, напр. "(en)" - не е звук.
  const raw = JSON.parse(output[0]).phonemes.join('').replace(/\([a-z-]+\)/g, '')
  // phoneme_counts = кои звуци е чувал гласът (и колко пъти).
  const known = config.phoneme_counts
  const phonemes = Array.from(raw).flatMap((p) => (p in known ? p : Array.from(CLOSEST[p] ?? p)))
  const map = config.phoneme_id_map
  // Моделът очаква: начало, после всяка фонема, следвана от "празно", край.
  const ids = [...map['^'], ...map['_']]
  for (let i = 0; i < phonemes.length; i++) {
    let p = phonemes[i]
    // Двугласните ("aɪ") са ЕДИН знак за новите гласове (Piper 1.5).
    const pair = p + (phonemes[i + 1] ?? '')
    if (clusters.has(pair) && pair in known) {
      p = pair
      i++
    }
    if (map[p]) ids.push(...map[p], ...map['_'])
  }
  return [...ids, ...map['$']]
}

async function speak({ lang, text }) {
  const voice = voices[lang]
  const ids = phonemeIds(text, voice)
  const { noise_scale, length_scale, noise_w } = voice.config.inference
  const result = await voice.session.run({
    input: new ort.Tensor('int64', BigInt64Array.from(ids, BigInt), [1, ids.length]),
    input_lengths: new ort.Tensor('int64', BigInt64Array.of(BigInt(ids.length)), [1]),
    scales: new ort.Tensor('float32', Float32Array.of(noise_scale, length_scale, noise_w), [3]),
  })
  return wav(result[voice.session.outputNames[0]].data, voice.config.audio.sample_rate)
}

// Звукът от мрежата са числа от -1 до 1; WAV = 44 байта заглавие + 16-битови числа.
function wav(samples, rate) {
  const buffer = new ArrayBuffer(44 + samples.length * 2)
  const view = new DataView(buffer)
  const ascii = (at, s) => [...s].forEach((c, i) => view.setUint8(at + i, c.charCodeAt(0)))
  ascii(0, 'RIFF')
  view.setUint32(4, 36 + samples.length * 2, true)
  ascii(8, 'WAVEfmt ')
  view.setUint32(16, 16, true)
  view.setUint16(20, 1, true) // PCM
  view.setUint16(22, 1, true) // моно
  view.setUint32(24, rate, true)
  view.setUint32(28, rate * 2, true)
  view.setUint16(32, 2, true)
  view.setUint16(34, 16, true)
  ascii(36, 'data')
  view.setUint32(40, samples.length * 2, true)
  for (let i = 0; i < samples.length; i++)
    view.setInt16(44 + i * 2, Math.max(-1, Math.min(1, samples[i])) * 32767, true)
  return buffer
}

// Едно по едно: ONNX сесията не може да смята две изречения едновременно.
let queue = Promise.resolve()
self.onmessage = ({ data }) => {
  queue = queue.then(async () => {
    try {
      const result = data.type === 'load' ? await load(data) : await speak(data)
      self.postMessage({ id: data.id, wav: result }, result ? [result] : [])
    } catch (e) {
      self.postMessage({ id: data.id, error: String(e?.message ?? e) })
    }
  })
}
