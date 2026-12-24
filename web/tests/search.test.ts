// Тестове на сливането на резултатите и на филтрите (npm test).
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { mergeResults } from '../src/lib/mergeResults.ts'
import { activeCount, activeSources, emptyFilters, relevant } from '../src/lib/searchFilters.ts'
import type { FoundWork, SearchSource } from '../src/lib/types.ts'

const work = (id: string, extra: Partial<FoundWork> = {}): FoundWork => ({
  id,
  title: `Заглавие номер ${id}`,
  authors: ['Иван Петров'],
  moreAuthors: false,
  firstAuthorOnly: false,
  year: 2020,
  venue: '',
  type: '',
  language: '',
  doi: '',
  citedBy: 0,
  openAccess: false,
  fullTextUrl: '',
  abstract: '',
  url: `https://example.org/${id}`,
  ...extra,
})

const titles = (list: { title: string }[]) => list.map((w) => w.title)

test('една статия от две бази се показва веднъж, с двата записа', () => {
  const [w, ...rest] = mergeResults(
    [
      { source: 'scopus', results: [work('s', { doi: 'https://doi.org/10.1/A', citedBy: 12, authors: ['Petrov I.'], firstAuthorOnly: true })] },
      { source: 'openalex', results: [work('o', { doi: 'https://doi.org/10.1/a', citedBy: 20, abstract: 'Резюме', authors: ['Ivan Petrov', 'Ana Ilieva'] })] },
    ],
    '',
  )
  assert.equal(rest.length, 0)
  assert.deepEqual(
    w.records.map((r) => [r.source, r.citedBy]),
    [['scopus', 12], ['openalex', 20]],
  )
  // Липсващото идва от другата база: Scopus няма резюме и дава само първия автор.
  assert.equal(w.abstract, 'Резюме')
  assert.deepEqual(w.authors, ['Ivan Petrov', 'Ana Ilieva'])
  assert.equal(w.firstAuthorOnly, false)
})

test('без DOI се сравняват заглавието и годината', () => {
  const long = 'Milk yield of local sheep breeds'
  const merge = (a: Partial<FoundWork>, b: Partial<FoundWork>) =>
    mergeResults([{ source: 'wos', results: [work('1', a)] }, { source: 'pubmed', results: [work('2', b)] }], '').length
  assert.equal(merge({ title: long }, { title: 'MILK yield of local sheep-breeds.', year: 2021, doi: 'https://doi.org/10.1/x' }), 1)
  assert.equal(merge({ title: long }, { title: long, year: 2015 }), 2)
  assert.equal(merge({ title: 'Editorial' }, { title: 'Editorial' }), 2) // твърде кратко, за да е знак
  assert.equal(merge({ title: long, doi: 'https://doi.org/10.1/x' }, { title: long, doi: 'https://doi.org/10.1/y' }), 2)
})

test('записите се свързват и през трета база', () => {
  // OpenAlex няма DOI, PubMed пише заглавието другояче - Scopus ги събира.
  const title = 'Milk yield of local sheep breeds'
  const list = mergeResults(
    [
      { source: 'openalex', results: [work('1', { title })] },
      { source: 'scopus', results: [work('2', { title, doi: 'https://doi.org/10.1/x' })] },
      { source: 'pubmed', results: [work('3', { title: 'Milk yield [in sheep]', doi: 'https://doi.org/10.1/X' }), work('3', { doi: 'https://doi.org/10.1/x' })] },
    ],
    '',
  )
  assert.deepEqual(list.map((w) => w.records.map((r) => r.source)), [['openalex', 'scopus', 'pubmed']])
})

test('намереното и в двете бази излиза напред', () => {
  const both = { doi: 'https://doi.org/10.1/both', title: 'И в двете' }
  const list = mergeResults(
    [
      { source: 'openalex', results: [work('1', { title: 'Първо в OpenAlex' }), work('2', both)] },
      { source: 'scopus', results: [work('3', { title: 'Първо в Scopus' }), work('4', both)] },
    ],
    '',
  )
  assert.deepEqual(titles(list), ['И в двете', 'Първо в OpenAlex', 'Първо в Scopus'])
})

test('подредбата по година и по цитирания е обща за всички бази', () => {
  const lists = [
    { source: 'openalex', results: [work('1', { title: 'A', year: 2024, citedBy: 1 }), work('2', { title: 'B', year: 2019, citedBy: 9 })] },
    { source: 'scopus', results: [work('3', { title: 'C', year: 2022, citedBy: 5 })] },
  ]
  assert.deepEqual(titles(mergeResults(lists, 'newest')), ['A', 'C', 'B'])
  assert.deepEqual(titles(mergeResults(lists, 'cited')), ['B', 'C', 'A'])
})

test('новата порция не размества вече показаното', () => {
  const first = mergeResults([{ source: 'openalex', results: [work('1', { doi: 'https://doi.org/10.1/1' }), work('2')] }], '')
  const all = mergeResults([{ source: 'scopus', results: [work('3'), work('4', { doi: 'https://doi.org/10.1/1' })] }], '', first)
  assert.deepEqual(all.map((w) => w.key), ['openalex:1', 'openalex:2', 'scopus:3'])
  assert.deepEqual(all[0].records.map((r) => r.source), ['openalex', 'scopus'])
  assert.equal(first[0].records.length, 1) // старият списък не е пипнат
})

const sources: SearchSource[] = [
  { key: 'openalex', name: 'OpenAlex', ready: true, filters: ['type', 'year', 'lang', 'field', 'oa', 'uni', 'cited'], types: ['article', 'book', 'dissertation'] },
  { key: 'pubmed', name: 'PubMed', ready: true, filters: ['type', 'year', 'lang'], types: ['article', 'book'] },
  { key: 'scopus', name: 'Scopus', ready: false, filters: ['type', 'year', 'lang', 'field', 'oa', 'uni', 'cited'], types: ['article'] },
]
const filters = { ...emptyFilters(), types: ['article', 'dissertation'], fields: [27], langs: ['bg'], from: 2020, sort: 'cited', category: 3 }

test('питаме само включените бази', () => {
  assert.deepEqual(activeSources(filters, sources).map((s) => s.key), ['openalex', 'pubmed'])
  assert.deepEqual(activeSources({ ...filters, source: 'pubmed' }, sources).map((s) => s.key), ['pubmed'])
  assert.deepEqual(activeSources({ ...filters, source: 'scopus' }, sources), [])
  assert.deepEqual(activeSources({ ...filters, source: 'library' }, sources), [])
})

test('остават само филтрите, които важат за избраното място', () => {
  const all = relevant(filters, sources)
  assert.deepEqual([all.types, all.fields, all.sort, all.category], [['article', 'dissertation'], [27], 'cited', 3])
  assert.equal(activeCount(all), 6)

  const pubmed = relevant({ ...filters, source: 'pubmed' }, sources)
  assert.deepEqual([pubmed.types, pubmed.fields, pubmed.langs, pubmed.sort, pubmed.category], [['article'], [], ['bg'], '', 0])

  const library = relevant({ ...filters, source: 'library' }, sources)
  assert.deepEqual([library.types, library.from, library.category], [[], 2020, 3])
})
