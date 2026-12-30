// „Мои книги“: изтеглените на това устройство. Четат се и без интернет.
//
// Книгата стои в IndexedDB - шифрована и на парчета (вж. bookVault.ts). Това е
// като заем: без връзка се чете 14 дни, а при всяко отваряне на приложението
// с интернет срокът започва отначало. Така копие на книга, махната от
// библиотеката, или на студент, който вече не учи тук, не остава завинаги.
//
// Какво е изтеглил студентът, сървърът не записва.
import { api, ApiError, contentUrl } from './api'
import { ChunkedFile, newKey, seal, toChunks, unseal, type Sealed } from './bookVault'
import type { Edition } from './types'

export const LOAN_DAYS = 14
const DAY = 24 * 3600_000

export interface MyBook {
  id: number
  owner: string // имейл - на общ компютър всеки вижда само своите
  edition: Edition
  key: CryptoKey
  until: number // докога се чете без интернет
  openedAt: number // последно отваряна (или изтеглена)
  pages: number // 0 = още не е отваряна
  position: string // докъде е стигнал
  unsent: boolean // position още не е стигнала до сървъра
}

// --- IndexedDB: два "склада" - данните на книгите и парчетата им -------------

const done = <T>(request: IDBRequest<T>) =>
  new Promise<T>((resolve, reject) => {
    request.onsuccess = () => resolve(request.result)
    request.onerror = () => reject(request.error)
  })

let database: Promise<IDBDatabase> | undefined
function open(): Promise<IDBDatabase> {
  if (!database) {
    const request = indexedDB.open('library-books', 1)
    request.onupgradeneeded = () => {
      request.result.createObjectStore('books', { keyPath: 'id' })
      request.result.createObjectStore('chunks') // ключ [книга, номер]
    }
    database = done(request)
    // Телефонът понякога затваря базата на заспало приложение - отваря се пак.
    database.then((db) => (db.onclose = () => (database = undefined))).catch(() => (database = undefined))
  }
  return database
}
const store = async (name: 'books' | 'chunks', mode: IDBTransactionMode = 'readwrite') =>
  (await open()).transaction(name, mode).objectStore(name)
const dropChunks = async (id: number) =>
  done((await store('chunks')).delete(IDBKeyRange.bound([id, 0], [id, Infinity])))

class MyBooks {
  list = $state.raw<MyBook[]>([])
  downloads = $state<Record<number, { edition: Edition; percent: number }>>({})
  errors = $state<Record<number, string>>({}) // защо не е станало изтеглянето
  gone = $state<string[]>([]) // заглавия, които библиотеката е махнала
  #owner = ''
  #aborts = new Map<number, AbortController>()
  #refreshedAt = 0

  find(id: number): MyBook | undefined {
    return this.list.find((b) => b.id === id)
  }
  // Срокът е минал: копието е тук, но се отваря чак след връзка със сървъра.
  readonly expired = (book: MyBook) => Date.now() > book.until

  // Кой е влязъл. Останалото от друг студент се изтрива.
  async load(owner: string) {
    this.#owner = owner
    try {
      const all: MyBook[] = await done((await store('books', 'readonly')).getAll())
      for (const b of all) if (b.owner !== owner) await this.#erase(b.id)
      this.list = all.filter((b) => b.owner === owner)
    } catch {
      this.list = [] // напр. частен прозорец, в който браузърът не пази данни
    }
  }

  async download(edition: Edition) {
    const { id } = edition
    if (this.downloads[id]) return
    const abort = new AbortController()
    this.#aborts.set(id, abort)
    this.downloads[id] = { edition, percent: 0 }
    delete this.errors[id]
    try {
      const { quota = Infinity, usage = 0 } = (await navigator.storage?.estimate?.()) ?? {}
      if (quota - usage < edition.size * 1.1) throw new Error('Няма достатъчно място на устройството.')
      void navigator.storage?.persist?.() // да не изтрие браузърът книгите, когато му трябва място

      // no-store: иначе в кеша на браузъра остава и нешифрован файл.
      const response = await fetch(contentUrl(id), { credentials: 'same-origin', cache: 'no-store', signal: abort.signal })
      if (!response.ok || !response.body) throw new Error('Файлът не може да бъде изтеглен.')
      const key = await newKey()
      await dropChunks(id) // останали от прекъснато изтегляне
      let index = 0
      let size = 0
      for await (const chunk of toChunks(response.body)) {
        const sealed = await seal(key, id, index, chunk)
        await done((await store('chunks')).put(sealed, [id, index++]))
        size += chunk.length
        this.downloads[id].percent = Math.floor((size / edition.size) * 100)
      }
      if (size !== edition.size) throw new Error('Изтеглянето прекъсна.')
      abort.signal.throwIfAborted()
      // Записът на книгата е последен: има ли го, значи всичко е тук.
      await this.#save({
        id, owner: this.#owner, key, edition: $state.snapshot(edition), until: Date.now() + LOAN_DAYS * DAY,
        openedAt: Date.now(), pages: 0, position: edition.progress ?? '', unsent: false,
      })
    } catch (e) {
      await dropChunks(id).catch(() => {})
      if (!abort.signal.aborted) {
        const lost = e instanceof TypeError // така fetch казва "няма връзка"
        this.errors[id] = lost ? 'Връзката прекъсна. Опитайте пак.' : (e as Error).message
      }
    } finally {
      delete this.downloads[id]
      this.#aborts.delete(id)
    }
  }

  cancel(id: number) {
    this.#aborts.get(id)?.abort()
  }

  // Файлът за четеца.
  file({ id, key, edition }: MyBook): ChunkedFile {
    return new ChunkedFile(edition.size, async (index) => {
      const sealed: Sealed | undefined = await done((await store('chunks', 'readonly')).get([id, index]))
      if (!sealed) throw new Error('липсва парче')
      return unseal(key, id, index, sealed)
    })
  }

  async opened(id: number, pages: number) {
    const book = this.find(id)
    if (book) await this.#save({ ...book, pages, openedAt: Date.now() })
  }

  // Докъде е стигнал: първо тук, после на сървъра (за другите му устройства).
  async moved(id: number, position: string) {
    const book = this.find(id)
    if (!book) return
    await this.#save({ ...book, position, unsent: true })
    await api.put(`/editions/${id}/progress`, { position })
    const now = this.find(id)
    if (now?.position === position) await this.#save({ ...now, unsent: false })
  }

  // Има връзка: срокът тече отначало, а данните се сверяват с библиотеката.
  async refresh(evenIfRecent = false) {
    if (!evenIfRecent && Date.now() - this.#refreshedAt < DAY / 4) return
    this.#refreshedAt = Date.now()
    for (const { id } of this.list) {
      try {
        const before = this.find(id)
        if (!before) continue
        if (before.unsent) await this.moved(id, before.position)
        const edition = await api.get<Edition>(`/editions/${id}`)
        const book = this.find(id)
        if (!book) continue
        if (edition.file !== book.edition.file) await this.#lose(book) // номерът вече е на друга книга
        else
          await this.#save({
            ...book, edition, until: Date.now() + LOAN_DAYS * DAY,
            position: book.unsent ? book.position : (edition.progress ?? ''),
          })
      } catch (e) {
        const book = this.find(id)
        if (book && e instanceof ApiError && e.status === 404) await this.#lose(book)
        else {
          this.#refreshedAt = 0 // без връзка или без вход - пак при следващия случай
          return
        }
      }
    }
  }

  async remove(id: number) {
    await this.#erase(id)
    this.list = this.list.filter((b) => b.id !== id)
  }

  // Изход: на общ компютър не бива да остане нищо.
  async clear() {
    for (const id of this.#aborts.keys()) this.cancel(id)
    this.list = []
    this.gone = []
    this.errors = {}
    await done((await store('books')).clear())
    await done((await store('chunks')).clear())
  }

  async #lose(book: MyBook) {
    await this.remove(book.id)
    this.gone.push(book.edition.title)
  }

  async #save(book: MyBook) {
    await done((await store('books')).put(book))
    this.list = [...this.list.filter((b) => b.id !== book.id), book]
  }

  async #erase(id: number) {
    await done((await store('books')).delete(id))
    await dropChunks(id)
  }
}

export const myBooks = new MyBooks()
