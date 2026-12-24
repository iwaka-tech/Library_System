// Преводач английски -> български, който работи В САМИЯ БРАУЗЪР.
//
// Същият модел и същата програма (Bergamot, WebAssembly), с които Firefox
// превежда страници. Затова няма API, ключ, лимит и цена, а текстът на
// книгата не се изпраща на никого.
//
// Смятането е в отделна нишка (Web Worker) - иначе страницата би замръзвала,
// докато се превежда.
import { fetchModelFiles, gunzip, type Progress } from './aiFiles'

const PAIR = { from: 'en', to: 'bg' }

let worker: Worker | null = null
let ready: Promise<void> | null = null
let serial = 0
const pending = new Map<number, { resolve: (v: unknown) => void; reject: (e: Error) => void }>()

// Обаждане до функция в нишката: изпраща се номерирано съобщение, а
// отговорът със същия номер изпълнява обещанието.
function call(name: string, ...args: unknown[]): Promise<unknown> {
  return new Promise((resolve, reject) => {
    if (!worker) return reject(new Error('Преводачът е спрян.'))
    pending.set(++serial, { resolve, reject })
    worker.postMessage({ id: serial, name, args })
  })
}

export function loadTranslator(onProgress: Progress): Promise<void> {
  ready ??= start(onProgress).catch((e) => {
    disposeTranslator() // неуспехът не се помни - следващият опит започва отначало
    throw e
  })
  return ready
}

async function start(onProgress: Progress) {
  worker = new Worker('/ai/runtime/translator-worker.js')
  worker.onmessage = ({ data }) => {
    const request = pending.get(data.id)
    pending.delete(data.id)
    if (data.error) request?.reject(new Error(data.error.message))
    else request?.resolve(data.result)
  }
  worker.onerror = () => failAll('Преводачът не може да се стартира.')

  const files = await fetchModelFiles(['en-bg/model.bin.gz', 'en-bg/lex.bin.gz', 'en-bg/vocab.spm.gz'], onProgress)
  const [model, shortlist, vocab] = await Promise.all(files.map(gunzip))
  await call('initialize', { cacheSize: 0 })
  await call('loadTranslationModel', PAIR, { model, shortlist, vocabs: [vocab], qualityModel: null, config: {} })
}

export async function translate(text: string): Promise<string> {
  const [result] = (await call('translate', { models: [PAIR], texts: [{ text, html: false }] })) as {
    target: { text: string }
  }[]
  return result.target.text
}

function failAll(message: string) {
  for (const { reject } of pending.values()) reject(new Error(message))
  pending.clear()
}

// Освобождава паметта (~150 MB), когато студентът излезе от четеца.
export function disposeTranslator() {
  worker?.terminate()
  worker = null
  ready = null
  failAll('Преводачът е спрян.')
}
