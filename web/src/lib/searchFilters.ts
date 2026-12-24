// Филтрите на "Търсене навсякъде" и как се пазят в адреса
// (#/search/химия?type=article,book&from=2015). Така бутонът "Назад"
// връща предишния филтър, а търсенето може да се сподели като връзка.
//
// Подбрани са като в системите за откриване на библиотеките (EBSCO
// Discovery, Primo): къде, вид, година, език, научна област, достъп.

import type { SearchSource } from './types'

export interface SearchFilters {
  // 'all', 'library', 'world' (всички бази), ключ на база ('scopus'...),
  // 'db:<id>' или 'ext:<ключ>' - база, която само отваряме
  source: string
  types: string[]
  fields: number[]
  langs: string[]
  from: number // 0 = без ограничение
  to: number
  oa: boolean
  uni: boolean
  sort: string // '' | 'newest' | 'cited'
  category: number
  format: string
}

export const emptyFilters = (): SearchFilters => ({
  source: 'all',
  types: [],
  fields: [],
  langs: [],
  from: 0,
  to: 0,
  oa: false,
  uni: false,
  sort: '',
  category: 0,
  format: '',
})

const list = (v: string | null) => (v ? v.split(',').filter(Boolean) : [])
const year = (v: string | null) => {
  const n = Number(v)
  return n >= 1000 && n <= 2100 ? n : 0
}

export function filtersFromParams(p: URLSearchParams): SearchFilters {
  return {
    source: p.get('in') || 'all',
    types: list(p.get('type')).filter((t) => t in typeLabels),
    fields: list(p.get('field')).map(Number).filter((n) => n in fieldLabels),
    langs: list(p.get('lang')).filter((l) => l in langLabels),
    from: year(p.get('from')),
    to: year(p.get('to')),
    oa: p.get('oa') === '1',
    uni: p.get('uni') === '1',
    sort: ['newest', 'cited'].includes(p.get('sort') ?? '') ? p.get('sort')! : '',
    category: Number(p.get('category')) || 0,
    format: p.get('format') ?? '',
  }
}

// Само зададените филтри - адресът остава кратък.
export function filtersToParams(f: SearchFilters): URLSearchParams {
  const p = new URLSearchParams()
  if (f.source !== 'all') p.set('in', f.source)
  if (f.types.length) p.set('type', f.types.join(','))
  if (f.fields.length) p.set('field', f.fields.join(','))
  if (f.langs.length) p.set('lang', f.langs.join(','))
  if (f.from) p.set('from', String(f.from))
  if (f.to) p.set('to', String(f.to))
  if (f.oa) p.set('oa', '1')
  if (f.uni) p.set('uni', '1')
  if (f.sort) p.set('sort', f.sort)
  if (f.category) p.set('category', String(f.category))
  if (f.format) p.set('format', f.format)
  return p
}

export function searchPath(q: string, f: SearchFilters): string {
  const params = filtersToParams(f).toString()
  return `/search/${encodeURIComponent(q)}${params ? `?${params}` : ''}`
}

export const searchesLibrary = (f: SearchFilters) => f.source === 'all' || f.source === 'library'

// Базите, които питаме при избраното "Къде да търся".
export function activeSources(f: SearchFilters, sources: SearchSource[]): SearchSource[] {
  const ready = sources.filter((s) => s.ready)
  return f.source === 'all' || f.source === 'world' ? ready : ready.filter((s) => s.key === f.source)
}

// Само филтрите, които ВАЖАТ за избраното място: Web of Science например
// не различава език. При няколко бази филтърът остава, щом поне една го
// може, а останалите не участват - сървърът казва защо.
export function relevant(f: SearchFilters, sources: SearchSource[]): SearchFilters {
  const active = activeSources(f, sources)
  const can = (filter: string) => active.some((s) => s.filters.includes(filter))
  const library = searchesLibrary(f)
  return {
    source: f.source,
    types: f.types.filter((t) => active.some((s) => s.types.includes(t))),
    fields: can('field') ? f.fields : [],
    langs: can('lang') ? f.langs : [],
    from: library || can('year') ? f.from : 0,
    to: library || can('year') ? f.to : 0,
    oa: f.oa && can('oa'),
    uni: f.uni && can('uni'),
    sort: active.length && (f.sort !== 'cited' || can('cited')) ? f.sort : '',
    category: library ? f.category : 0,
    format: library ? f.format : '',
  }
}

// Броят на избраните филтри (за бутона "Филтри (3)" на телефон).
export const activeCount = (f: SearchFilters) =>
  f.types.length +
  f.fields.length +
  f.langs.length +
  [f.source !== 'all', f.from || f.to, f.oa, f.uni, f.category, f.format].filter(Boolean).length

// Видове публикации (същият списък като на сървъра - searchquery.cpp).
export const typeLabels: Record<string, string> = {
  article: 'Статия',
  review: 'Обзорна статия',
  book: 'Книга',
  'book-chapter': 'Глава от книга',
  dissertation: 'Дисертация',
  'conference-paper': 'Доклад от конференция',
  preprint: 'Препринт',
  report: 'Отчет',
  dataset: 'Данни',
}

// Научните области на OpenAlex (по класификацията ASJC на Scopus).
export const fieldLabels: Record<number, string> = {
  11: 'Аграрни и биологични науки',
  12: 'Изкуства и хуманитарни науки',
  13: 'Биохимия, генетика и молекулярна биология',
  14: 'Бизнес, мениджмънт и счетоводство',
  15: 'Химично инженерство',
  16: 'Химия',
  17: 'Компютърни науки',
  18: 'Науки за вземане на решения',
  19: 'Науки за Земята',
  20: 'Икономика и финанси',
  21: 'Енергетика',
  22: 'Инженерни науки',
  23: 'Науки за околната среда',
  24: 'Имунология и микробиология',
  25: 'Материалознание',
  26: 'Математика',
  27: 'Медицина',
  28: 'Невронауки',
  29: 'Здравни грижи',
  30: 'Фармакология и токсикология',
  31: 'Физика и астрономия',
  32: 'Психология',
  33: 'Социални науки',
  34: 'Ветеринарна медицина',
  35: 'Дентална медицина',
  36: 'Здравни професии',
}

export const langLabels: Record<string, string> = {
  bg: 'Български',
  en: 'Английски',
  ru: 'Руски',
  de: 'Немски',
  fr: 'Френски',
  es: 'Испански',
}

// Google Scholar няма програмен достъп - само го отваряме със заявката.
export const freeEngines: { key: string; name: string; searchUrl: string }[] = [
  { key: 'scholar', name: 'Google Scholar', searchUrl: 'https://scholar.google.com/scholar?q={q}' },
]
