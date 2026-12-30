import { filtersFromParams, type SearchFilters } from './searchFilters'

// Мини "рутер": екранът се определя от частта след # в адреса
// (#/books, #/book/5, #/read/5, #/search/<заявка>, #/ask). Така бутонът "Назад" на телефона работи,
// а сървърът не трябва да знае за тези адреси.

export type Route =
  | { name: 'start' } // празен адрес - къде да се отиде, решава App
  | { name: 'books' }
  | { name: 'book'; id: number; summary: boolean } // summary - отворено направо на резюмето
  | { name: 'read'; id: number }
  | { name: 'search'; q: string; filters: SearchFilters }
  | { name: 'ask'; about: string }
  | { name: 'account' }

function safeDecode(s: string): string {
  try {
    return decodeURIComponent(s)
  } catch {
    return ''
  }
}

function parse(hash: string): Route {
  // Частта след "?" са филтрите на търсенето.
  const [path, query = ''] = hash.replace(/^#/, '').split('?')
  const [, screen, id] = path.split('/')
  const n = Number(id)
  if (screen === 'books') return { name: 'books' }
  if (screen === 'book' && n > 0) return { name: 'book', id: n, summary: query === 'summary' }
  if (screen === 'read' && n > 0) return { name: 'read', id: n }
  if (screen === 'search')
    return { name: 'search', q: safeDecode(id ?? ''), filters: filtersFromParams(new URLSearchParams(query)) }
  if (screen === 'ask') return { name: 'ask', about: new URLSearchParams(query).get('about') ?? '' }
  if (screen === 'account') return { name: 'account' }
  return { name: 'start' }
}

export const router = $state({ route: parse(location.hash) })

window.addEventListener('hashchange', () => {
  router.route = parse(location.hash)
})

// Адресът на „Питай библиотеката“ за дадена книга или статия.
export const askPath = (about: string) => `/ask?about=${encodeURIComponent(about)}`

export function go(path: string) {
  location.hash = path
}

// Без нова стъпка в историята: „Назад“ не се връща на стария адрес.
export function replace(path: string) {
  history.replaceState(null, '', `#${path}`)
  router.route = parse(location.hash)
}
