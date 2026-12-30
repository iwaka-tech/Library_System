// Бутонът „Резюме“: кратко обобщение на книга от ИИ.
//
// Сървърът търси какво пише за книгата в интернет и ИИ го обобщава. Готовото
// се пази там и следващите го получават веднага. Ако в интернет няма нищо
// (често е така с нашите учебници), пращаме първите страници - заглавието,
// съдържанието и предговора. Такова резюме вижда само този студент.
import { noQuestionsText } from './aiText'
import { api, type ApiError } from './api'
import type { Edition, Summary } from './types'

type Step =
  | 'web' // търси в интернет и пише
  | 'pages' // чете първите страници и пише
  | 'done'
  | 'login' // трябва вход в ИИ
  | 'none' // няма от какво да се направи
  | 'error'

// Направените по първите страници сървърът не пази. Помнят се тук, за да не
// отива по един въпрос към ИИ при всяко отваряне.
const KEY = 'library.summaries'
type Kept = Record<number, { file: string; summary: Summary }>
function kept(): Kept {
  try {
    return JSON.parse(localStorage.getItem(KEY) ?? '{}')
  } catch {
    return {}
  }
}

class Summaries {
  book = $state<Edition | null>(null) // за коя книга е отворено прозорчето
  step = $state<Step>('web')
  result = $state<Summary | null>(null)
  error = $state('')
  #ready = new Map<number, Summary>() // вече показаните - без нова заявка
  #run = 0

  show(book: Edition) {
    this.book = book
    void this.load()
  }

  close() {
    this.book = null // започнатото продължава на сървъра и остава за следващия път
    this.#run++
  }

  async load() {
    const book = this.book
    if (!book) return
    const run = ++this.#run
    const here = kept()[book.id]
    this.result = this.#ready.get(book.id) ?? (here?.file === book.file ? here.summary : null)
    this.step = this.result ? 'done' : 'web'
    if (this.result) return
    const address = `/editions/${book.id}/summary`
    try {
      const summary = await api.post<Summary>(address).catch(async (e: ApiError) => {
        if (e.code !== 'nothing_found' || !book.readable) throw e
        if (run === this.#run) this.step = 'pages'
        const { firstPages } = await import('./firstPages')
        const pages = await firstPages(book.id)
        if (!pages) throw e // сканирани страници без текст
        return api.post<Summary>(address, { pages })
      })
      this.#ready.set(book.id, summary)
      if (!summary.shared) localStorage.setItem(KEY, JSON.stringify({ ...kept(), [book.id]: { file: book.file, summary } }))
      if (run !== this.#run) return
      this.result = summary
      this.step = 'done'
    } catch (e) {
      if (run !== this.#run) return
      const { code, message } = e as ApiError
      this.error = code === 'ai_quota' ? noQuestionsText() : message
      this.step = code === 'ai_key' ? 'login' : code === 'nothing_found' ? 'none' : 'error'
    }
  }

  forget() {
    this.close()
    this.#ready.clear()
    localStorage.removeItem(KEY)
  }
}

export const summaries = new Summaries()
