// ИИ глас (Piper) в браузъра: текст -> звук, без външна услуга.
// Самото смятане е в public/tts-worker.js.
import { fetchModelFiles, type Progress } from './aiFiles'

export type VoiceLang = 'bg' | 'en'

let worker: Worker | null = null
const voices = new Map<VoiceLang, Promise<void>>()
let serial = 0
const pending = new Map<number, { resolve: (v: ArrayBuffer) => void; reject: (e: Error) => void }>()

function call(message: Record<string, unknown>, transfer: Transferable[] = []): Promise<ArrayBuffer> {
  return new Promise((resolve, reject) => {
    if (!worker) return reject(new Error('Гласът е спрян.'))
    pending.set(++serial, { resolve, reject })
    worker.postMessage({ ...message, id: serial }, transfer)
  })
}

export function loadVoice(lang: VoiceLang, onProgress: Progress): Promise<void> {
  let voice = voices.get(lang)
  if (!voice) {
    voice = start(lang, onProgress).catch((e) => {
      disposeSpeech()
      throw e
    })
    voices.set(lang, voice)
  }
  return voice
}

async function start(lang: VoiceLang, onProgress: Progress) {
  if (!worker) {
    worker = new Worker('/tts-worker.js')
    worker.onmessage = ({ data }) => {
      const request = pending.get(data.id)
      pending.delete(data.id)
      if (data.error) request?.reject(new Error(`Гласът не проработи: ${data.error}`))
      else request?.resolve(data.wav)
    }
    worker.onerror = () => failAll('Гласът не може да се стартира.')
  }
  const [ortWasm, piperWasm, piperData, model, config] = await fetchModelFiles(
    [
      'runtime/ort-wasm-simd-threaded.wasm',
      'runtime/piper_phonemize.wasm',
      'runtime/piper_phonemize.data',
      `voices/${lang}.onnx`,
      `voices/${lang}.json`,
    ],
    onProgress,
  )
  const buffers = [ortWasm, piperWasm, piperData, model]
  await call(
    { type: 'load', lang, ortWasm, piperWasm, piperData, model, config: JSON.parse(new TextDecoder().decode(config)) },
    buffers, // прехвърлят се, а не се копират - иначе 100 MB биха били в паметта два пъти
  )
}

// Връща WAV файл с изговореното изречение.
export async function synthesize(lang: VoiceLang, text: string): Promise<Blob> {
  return new Blob([await call({ type: 'speak', lang, text })], { type: 'audio/wav' })
}

function failAll(message: string) {
  for (const { reject } of pending.values()) reject(new Error(message))
  pending.clear()
}

export function disposeSpeech() {
  worker?.terminate()
  worker = null
  voices.clear()
  failAll('Гласът е спрян.')
}
