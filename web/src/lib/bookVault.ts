// Изтеглените книги: рязане на парчета, шифроване и четене по малко.
//
// Защо шифровани: браузърът пази данните си като файлове в папката на профила
// и обикновен PDF оттам може просто да се копира. Ключът е на същото
// устройство, така че опитен човек пак би го извадил - мярката възпира, а не
// заключва (вж. docs/student-app-plan.md, т. 7).
//
// Защо на парчета: книга от 200 MB не бива да стои цяла в паметта на телефона.
// Четецът иска по малко байтове и се разшифрова само парчето, в което са.

export const CHUNK = 1024 * 1024

export interface Sealed {
  iv: Uint8Array<ArrayBuffer> // случайно за всяко парче - пази се до него
  data: ArrayBuffer
}

// false: JavaScript може да ползва ключа, но не и да го прочете.
export const newKey = () => crypto.subtle.generateKey({ name: 'AES-GCM', length: 256 }, false, ['encrypt', 'decrypt'])

// Книгата и номерът на парчето влизат в проверката: разменено или подменено
// парче не се отваря.
const settings = (iv: Uint8Array<ArrayBuffer>, book: number, index: number) => ({
  name: 'AES-GCM',
  iv,
  additionalData: new TextEncoder().encode(`${book}:${index}`),
})

export async function seal(key: CryptoKey, book: number, index: number, bytes: Uint8Array<ArrayBuffer>): Promise<Sealed> {
  const iv = crypto.getRandomValues(new Uint8Array(12))
  return { iv, data: await crypto.subtle.encrypt(settings(iv, book, index), key, bytes) }
}

export async function unseal(key: CryptoKey, book: number, index: number, { iv, data }: Sealed): Promise<Uint8Array<ArrayBuffer>> {
  return new Uint8Array(await crypto.subtle.decrypt(settings(iv, book, index), key, data))
}

// Мрежата дава данните на случайни порции -> равни парчета (последното е
// по-късо).
export async function* toChunks(stream: ReadableStream<Uint8Array>, size = CHUNK): AsyncGenerator<Uint8Array<ArrayBuffer>> {
  const reader = stream.getReader()
  let chunk = new Uint8Array(size)
  let filled = 0
  try {
    for (;;) {
      const { done, value } = await reader.read()
      if (done) break
      for (let at = 0; at < value.length; ) {
        const part = value.subarray(at, at + size - filled)
        chunk.set(part, filled)
        filled += part.length
        at += part.length
        if (filled < size) continue
        yield chunk
        chunk = new Uint8Array(size)
        filled = 0
      }
    }
    if (filled) yield chunk.slice(0, filled)
  } finally {
    void reader.cancel().catch(() => {}) // прекъснато по средата - мрежата спира
  }
}

// Файлът, сглобяван от парчетата при четене. load връща вече разшифровано
// парче; последните няколко се помнят, защото четецът чете наред.
export class ChunkedFile {
  readonly size: number
  readonly #load: (index: number) => Promise<Uint8Array>
  readonly #chunk: number
  readonly #recent = new Map<number, Promise<Uint8Array>>()

  constructor(size: number, load: (index: number) => Promise<Uint8Array>, chunk = CHUNK) {
    this.size = size
    this.#load = load
    this.#chunk = chunk
  }

  // Байтовете [begin, end).
  async read(begin: number, end: number): Promise<Uint8Array<ArrayBuffer>> {
    const out = new Uint8Array(Math.max(0, Math.min(end, this.size) - begin))
    for (let i = Math.floor(begin / this.#chunk); i * this.#chunk < begin + out.length; i++) {
      const start = i * this.#chunk
      const bytes = await this.#get(i)
      const from = Math.max(begin - start, 0)
      out.set(bytes.subarray(from, begin + out.length - start), start + from - begin)
    }
    return out
  }

  #get(index: number): Promise<Uint8Array> {
    const found = this.#recent.get(index)
    if (found) return found
    const loading = this.#load(index)
    loading.catch(() => this.#recent.delete(index)) // следващият опит чете пак
    this.#recent.set(index, loading)
    if (this.#recent.size > 4) this.#recent.delete(this.#recent.keys().next().value!)
    return loading
  }
}
