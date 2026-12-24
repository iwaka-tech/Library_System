// „Питай библиотеката“: въпросите на студента и отговорите им.
//
// Анонимните въпроси сървърът не свързва със студента. Ключовете им са в
// HttpOnly бисквитка на този браузър - JavaScript не ги вижда, а на друго
// устройство тези въпроси просто ги няма в списъка.
import { api } from './api'
import type { Identity, Question } from './types'

class Questions {
  list = $state<Question[]>([])
  identity = $state<Identity | null>(null) // null = още не е заредено
  unread = $derived(this.list.filter((q) => q.unread).length) // числото до „Питай“

  // Черновата е тук, а не в екрана: студентът може да отиде до каталога и
  // да се върне. Не се пази на диска - компютърът може да е общ.
  text = $state('')
  anonymous = $state(false)

  async load() {
    const { identity, items } = await api.get<{ identity: Identity; items: Question[] }>('/inquiries')
    this.identity = identity
    this.list = items
  }

  async ask(about: string) {
    const { text, anonymous } = this
    this.#put(await api.post<Question>('/inquiries', { text, about, anonymous }))
    this.text = ''
  }

  async write(id: number, text: string) {
    this.#put(await api.post<Question>(`/inquiries/${id}/messages`, { text }))
  }

  // Казваме до кое съобщение е видял: ако междувременно е дошъл още един
  // отговор, той остава нов.
  async seen(q: Question) {
    q.unread = false
    await api.put(`/inquiries/${q.id}/seen`, { message: q.messages.at(-1)!.id }).catch(() => {})
  }

  async remove(id: number) {
    await api.del(`/inquiries/${id}`)
    this.list = this.list.filter((q) => q.id !== id)
  }

  forget() {
    this.list = []
    this.identity = null
    this.text = ''
    this.anonymous = false
  }

  #put(question: Question) {
    this.list = [...this.list.filter((q) => q.id !== question.id), question]
  }
}

export const questions = new Questions()
