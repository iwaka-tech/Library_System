// Един общ списък от резултатите на няколко бази.
//
// Една статия често е и в OpenAlex, и в Scopus, и в PubMed. Показваме я
// веднъж, с връзка към записа ѝ във всяка база. Подредбата е по мястото ѝ
// във всички списъци: база не казва "колко е подходяща" статията, но я
// нарежда - първа в две бази е по-силен знак от първа само в една.

import type { FoundWork, SourceKey } from './types'

export interface MergedWork extends FoundWork {
  key: string // за списъка на екрана
  records: { source: SourceKey; url: string; citedBy: number }[]
}

const doiOf = (w: FoundWork) => w.doi.replace(/^https?:\/\/(dx\.)?doi\.org\//i, '').toLowerCase()

// Заглавието без препинателни знаци, главни букви и ударения.
const titleOf = (w: FoundWork) =>
  w.title
    .normalize('NFKD')
    .replace(/\p{M}/gu, '')
    .toLowerCase()
    .replace(/[^\p{L}\p{N}]+/gu, ' ')
    .trim()

// Добавя запис към вече намерена публикация: взима от него това, което ѝ липсва.
function absorb(into: MergedWork, w: FoundWork, source: SourceKey) {
  into.records.push({ source, url: w.url, citedBy: w.citedBy })
  if (into.firstAuthorOnly && w.authors.length) {
    into.authors = w.authors
    into.moreAuthors = w.moreAuthors
    into.firstAuthorOnly = w.firstAuthorOnly
  }
  into.abstract ||= w.abstract
  into.doi ||= w.doi
  into.venue ||= w.venue
  into.type ||= w.type
  into.year ||= w.year
  into.openAccess ||= w.openAccess
  into.fullTextUrl ||= w.fullTextUrl
}

export interface SourceResults {
  source: SourceKey
  results: FoundWork[]
}

interface Found {
  work: MergedWork
  score: number
}

// Слива една "порция" (по една страница от всяка база). already = вече
// показаните: повторенията отиват при тях, а редът им не се променя -
// списъкът не бива да се размества, докато студентът го чете.
export function mergeResults(lists: SourceResults[], sort: string, already: MergedWork[] = []): MergedWork[] {
  // Указатели като в края на книга: намираме повторението направо, вместо
  // да сравняваме всяка статия с всяка (при 1000 резултата - над секунда).
  const byDoi = new Map<string, Found>()
  const byTitle = new Map<string, Found[]>()
  const remember = (x: Found) => {
    const doi = doiOf(x.work)
    if (doi) byDoi.set(doi, x)
    const title = titleOf(x.work)
    if (title.length >= 20) byTitle.set(title, [...(byTitle.get(title) ?? []), x])
  }
  const find = (w: FoundWork) => {
    const doi = doiOf(w)
    if (doi && byDoi.has(doi)) return byDoi.get(doi)
    // Без DOI: еднакво заглавие и година. Кратките ("Editorial") не стигат.
    // Различен DOI значи друга публикация, дори заглавието да е същото.
    return byTitle.get(titleOf(w))?.find((x) => !(doi && x.work.doi) && Math.abs(x.work.year - w.year) <= 1)
  }

  const shown: Found[] = already.map((w) => ({ work: { ...w, records: [...w.records] }, score: 0 }))
  const fresh: Found[] = []
  shown.forEach(remember)
  for (const { source, results } of lists)
    results.forEach((w, position) => {
      // "Reciprocal rank fusion": 1-во място носи 1/61, 2-ро 1/62... Числото
      // 60 изглажда разликите, за да не решава всичко една база.
      const score = 1 / (61 + position)
      const same = find(w)
      if (!same) {
        const work = { ...w, key: `${source}:${w.id}`, records: [{ source, url: w.url, citedBy: w.citedBy }] }
        fresh.push({ work, score })
        remember(fresh[fresh.length - 1])
      } else if (!same.work.records.some((r) => r.source === source)) {
        absorb(same.work, w, source)
        same.score += score
        if (w.doi) byDoi.set(doiOf(w), same)
      } // иначе базата има два записа за едно и също - стига ни първият
    })
  // Базите вече са подредили по година/цитирания; след сливането - пак.
  const value = ({ work }: Found) =>
    sort === 'newest' ? work.year : sort === 'cited' ? Math.max(...work.records.map((r) => r.citedBy)) : 0
  fresh.sort((a, b) => value(b) - value(a) || b.score - a.score)
  return [...shown, ...fresh].map((x) => x.work)
}
