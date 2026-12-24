// Отчитане на времето за четене -> таб "Статистика" при библиотекаря.
// Статистиката е за книгите, не за хората: сървърът записва сесията без
// имейла на студента (вж. ReadingStats::recordSession).
//
// - Брои се само времето, в което страницата е видима И студентът е
//   действал в последните 5 минути (иначе е оставил телефона).
// - Сесиите се пазят в localStorage и се изпращат, щом има интернет.
//   Всяка има уникален clientId - ако се изпрати два пъти, сървърът я
//   брои веднъж.

import { api } from './api'

const QUEUE_KEY = 'library.pendingSessions'
const IDLE_MS = 5 * 60 * 1000

interface PendingSession {
  clientId: string
  editionId: number
  startedAt: string
  minutes: number
}

function loadQueue(): PendingSession[] {
  try {
    return JSON.parse(localStorage.getItem(QUEUE_KEY) ?? '[]')
  } catch {
    return []
  }
}

function saveQueue(queue: PendingSession[]) {
  localStorage.setItem(QUEUE_KEY, JSON.stringify(queue))
}

// Изпраща чакащите сесии; неизпратените остават за следващия път.
export async function flushSessions() {
  const queue = loadQueue()
  const left: PendingSession[] = []
  for (const s of queue) {
    try {
      await api.post('/reading-sessions', s)
    } catch (e: unknown) {
      // 422 = невалидна (напр. изтрито издание) - няма смисъл да се пробва пак.
      if (!(e instanceof Error && 'status' in e && (e as { status: number }).status === 422)) left.push(s)
    }
  }
  saveQueue(left)
}

window.addEventListener('online', () => void flushSessions())

export class ReadingTracker {
  private startedAt = new Date()
  private activeMs = 0
  private lastTick = Date.now()
  private lastActivity = Date.now()
  private timer: number
  private readonly onActivity = () => {
    this.lastActivity = Date.now()
  }
  private readonly onVisibility = () => {
    this.tick()
    if (document.hidden) this.save(false) // приложението е скрито - пазим какво е прочетено досега
  }

  constructor(private readonly editionId: number) {
    for (const ev of ['scroll', 'pointerdown', 'keydown', 'touchstart'])
      window.addEventListener(ev, this.onActivity, { passive: true, capture: true })
    document.addEventListener('visibilitychange', this.onVisibility)
    this.timer = window.setInterval(() => this.tick(), 15000)
  }

  // Слушането също е четене: студентът не пипа екрана, но книгата върви.
  touch() {
    this.lastActivity = Date.now()
  }

  private tick() {
    const now = Date.now()
    if (!document.hidden && now - this.lastActivity < IDLE_MS) this.activeMs += now - this.lastTick
    this.lastTick = now
  }

  // Записва прочетеното досега като отделна сесия (под 1 минута не се брои).
  private save(final: boolean) {
    const minutes = Math.round(this.activeMs / 60000)
    if (minutes >= 1) {
      const queue = loadQueue()
      queue.push({
        clientId: crypto.randomUUID(),
        editionId: this.editionId,
        startedAt: this.startedAt.toISOString(),
        minutes: Math.min(minutes, 1440),
      })
      saveQueue(queue)
      void flushSessions()
    }
    this.activeMs = 0
    this.startedAt = new Date()
    if (final) this.lastTick = Date.now()
  }

  stop() {
    this.tick()
    this.save(true)
    clearInterval(this.timer)
    for (const ev of ['scroll', 'pointerdown', 'keydown', 'touchstart'])
      window.removeEventListener(ev, this.onActivity, { capture: true })
    document.removeEventListener('visibilitychange', this.onVisibility)
  }
}
