// Бележките на студента към една книга.
//
// Черновата живее тук, а не в панела: студентът затваря панела, прелиства,
// маркира цитат - и продължава същата бележка. Записва се сама, малко след
// последната промяна.
import { api } from './api'
import { insertMarker, nextNumber, removeMarker, type Note, type NoteQuote } from './quotes'

export interface Draft {
  id: number // 0 = още не е записана
  body: string
  quotes: NoteQuote[]
}

const SAVE_AFTER_MS = 1200

export class Notes {
  list = $state<Note[]>([])
  draft = $state<Draft | null>(null)
  saving = $state(false)
  dirty = $state(false)
  error = $state('')
  cursor = 0 // къде в текста да влезе следващата препратка
  #edition: number
  #timer: number | undefined
  // Записванията вървят едно след друго: ако второто изпревари първото,
  // нова бележка би се създала два пъти.
  #queue: Promise<void> = Promise.resolve()

  constructor(edition: number) {
    this.#edition = edition
  }

  async load() {
    try {
      this.list = await api.get<Note[]>(`/editions/${this.#edition}/notes`)
    } catch (e) {
      this.error = (e as Error).message
    }
  }

  // Всички цитати от страницата - за оцветяване.
  quotesOn(page: number): NoteQuote[] {
    const editing = this.draft
    const notes = editing ? [...this.list.filter((n) => n.id !== editing.id), editing] : this.list
    return notes.flatMap((n) => n.quotes).filter((q) => Number(q.position) === page)
  }

  // Нова бележка или промяна на стара.
  async edit(note?: Note) {
    if (this.draft && !(await this.finish())) return
    this.draft = note
      ? { id: note.id, body: note.body, quotes: note.quotes.map((q) => ({ ...q })) }
      : { id: 0, body: '', quotes: [] }
    this.cursor = this.draft.body.length
  }

  changed() {
    this.dirty = true
    clearTimeout(this.#timer)
    this.#timer = window.setTimeout(() => void this.save(), SAVE_AFTER_MS)
  }

  // Добавя цитат в отворената бележка; ако няма - започва нова.
  async addQuote(quote: Omit<NoteQuote, 'number'>) {
    if (!this.draft) await this.edit()
    const draft = this.draft
    if (!draft) return
    const same = draft.quotes.find((q) => q.text === quote.text && q.position === quote.position)
    const number = same?.number ?? nextNumber(draft.quotes)
    if (!same) draft.quotes.push({ ...quote, number })
    const next = insertMarker(draft.body, this.cursor, number)
    draft.body = next.body
    this.cursor = next.cursor
    this.changed()
  }

  removeQuote(number: number) {
    if (!this.draft) return
    this.draft.quotes = this.draft.quotes.filter((q) => q.number !== number)
    this.draft.body = removeMarker(this.draft.body, number)
    this.cursor = this.draft.body.length
    this.changed()
  }

  save(): Promise<void> {
    clearTimeout(this.#timer)
    const draft = this.draft
    if (!draft || !this.dirty) return this.#queue
    this.dirty = false
    this.#queue = this.#queue.then(async () => {
      const { id, body, quotes } = $state.snapshot(draft)
      if (!body.trim() && !quotes.length) return // празното не се записва
      this.saving = true
      try {
        const saved = id
          ? await api.put<Note>(`/notes/${id}`, { body, quotes })
          : await api.post<Note>(`/editions/${this.#edition}/notes`, { body, quotes })
        draft.id = saved.id
        const at = this.list.findIndex((n) => n.id === saved.id)
        if (at < 0) this.list.push(saved)
        else this.list[at] = saved
        this.error = ''
      } catch (e) {
        this.dirty = true
        this.error = `Бележката още не е записана: ${(e as Error).message}`
      } finally {
        this.saving = false
      }
    })
    return this.#queue
  }

  // false = не е записана, черновата остава отворена.
  async finish(): Promise<boolean> {
    await this.save()
    const draft = this.draft
    if (!draft) return true
    if (this.dirty) return false
    this.draft = null
    if (draft.id && !draft.body.trim() && !draft.quotes.length) await this.remove(draft.id)
    return true
  }

  async remove(id: number) {
    try {
      await api.del(`/notes/${id}`)
      this.list = this.list.filter((n) => n.id !== id)
      this.error = ''
    } catch (e) {
      this.error = (e as Error).message
    }
  }

  // Готова бележка наведнъж (напр. обяснение от ИИ).
  async add(body: string, quotes: NoteQuote[]) {
    const saved = await api.post<Note>(`/editions/${this.#edition}/notes`, { body, quotes })
    this.list.push(saved)
  }
}
