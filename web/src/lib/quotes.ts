// Цитати в бележките: намиране на цитата в страницата и препратките "[1]".
// Само чисти функции (без екран и мрежа) - затова се проверяват с npm test.

export interface NoteQuote {
  number: number // номерът в текста на бележката: [1], [2]...
  position: string // страница
  start: number // къде в страницата започва (вж. normalize)
  text: string
}

export interface Note {
  id: number
  body: string
  createdAt: string
  updatedAt: string
  quotes: NoteQuote[]
}

export const MAX_QUOTE = 2000 // колкото приема и сървърът

// Текст без интервали и тирета + откъде е дошъл всеки знак. Цитатът е
// "изчистен" (слепени пренесени думи, един интервал), а страницата не е -
// сравняват се само буквите.
export function normalize(text: string): { text: string; map: number[] } {
  let out = ''
  const map: number[] = []
  for (let i = 0; i < text.length; i++) {
    if (/[\s\-\u00ad\u2010\u2011]/.test(text[i])) continue
    out += text[i]
    map.push(i)
  }
  return { text: out, map }
}

// Къде почва абзац в показания текст (index) и колко букви от страницата има
// преди него (at). В подредения наново текст (pageFlow.ts) двете се
// разминават: колонтитулите ги няма, а таблиците са картинки.
export interface Place {
  index: number
  at: number
}

// Къде е цитатът в текста на страницата: [от, до). Ако се среща няколко
// пъти, взима се най-близкият до запомненото място.
export function findQuote(pageText: string, quote: string, start: number, places: Place[] = []): [number, number] | null {
  const page = normalize(pageText)
  const wanted = normalize(quote).text
  if (!wanted) return null
  // Колко букви от страницата има преди n-тата показана.
  const before = (n: number) => {
    const place = places.findLast((p) => p.index <= page.map[n])
    return place ? place.at + n - page.map.findIndex((i) => i >= place.index) : n
  }
  let best = -1
  for (let at = page.text.indexOf(wanted); at >= 0; at = page.text.indexOf(wanted, at + 1))
    if (best < 0 || Math.abs(before(at) - start) < Math.abs(before(best) - start)) best = at
  return best < 0 ? null : [page.map[best], page.map[best + wanted.length - 1] + 1]
}

export const nextNumber = (quotes: NoteQuote[]) => Math.max(0, ...quotes.map((q) => q.number)) + 1

// Вмъква "[n]" на мястото на курсора, отделено с интервали от думите.
export function insertMarker(body: string, cursor: number, number: number): { body: string; cursor: number } {
  const at = Math.min(Math.max(cursor, 0), body.length)
  const before = body.slice(0, at)
  const after = body.slice(at)
  const marker = `${before && !/\s$/.test(before) ? ' ' : ''}[${number}]${/^[\s.,;:!?)]/.test(after) ? '' : ' '}`
  return { body: before + marker + after, cursor: at + marker.length }
}

export function removeMarker(body: string, number: number): string {
  return body.replaceAll(new RegExp(` ?\\[${number}\\]`, 'g'), '').replace(/^ +/, '')
}

// Бележката на парчета: обикновен текст и препратки. "[7]" без такъв цитат
// (студентът сам го е написал) си остава текст.
export type BodyPart = { text: string } | { quote: NoteQuote }
export function splitBody(body: string, quotes: NoteQuote[]): BodyPart[] {
  return body
    .split(/(\[\d+\])/)
    .filter(Boolean)
    .map((text) => {
      const quote = /^\[\d+\]$/.test(text) && quotes.find((q) => q.number === Number(text.slice(1, -1)))
      return quote ? { quote } : { text }
    })
}

export interface Source {
  title: string
  author: string
  year: number
}

export function citation(source: Source, page: string | number): string {
  const book = [source.author, source.title].filter(Boolean).join('. ')
  return `${book}${source.year ? `, ${source.year}` : ''}, стр. ${page}`
}

// Бележката като текст за курсова работа - с описан източник към всеки цитат.
export function noteAsText(note: Pick<Note, 'body' | 'quotes'>, source: Source): string {
  const quotes = note.quotes.map((q) => `[${q.number}] „${q.text}“ – ${citation(source, q.position)}`)
  return [note.body.trim(), quotes.join('\n')].filter(Boolean).join('\n\n')
}
