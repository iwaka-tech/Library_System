// Тестове на цитатите и препратките в бележките (npm test).
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { cleanSelection } from '../src/lib/pageText.ts'
import {
  findQuote,
  insertMarker,
  nextNumber,
  normalize,
  noteAsText,
  removeMarker,
  splitBody,
  type NoteQuote,
} from '../src/lib/quotes.ts'

const quote = (number: number, text = `цитат ${number}`): NoteQuote => ({ number, position: '12', start: 0, text })

test('маркираният текст се слепва от редовете на страницата', () => {
  assert.equal(cleanSelection('The hetero-\ngeneous  system\r\nworks. '), 'The heterogeneous system works.')
  assert.equal(cleanSelection('\n  \n'), '')
})

test('цитатът се намира, въпреки пренасянето и интервалите', () => {
  const page = 'Intro. The hetero-geneous   systemworks. End'
  const found = findQuote(page, 'heterogeneous system works', 0)
  assert.ok(found)
  assert.equal(page.slice(...found), 'hetero-geneous   systemworks')
  assert.equal(findQuote(page, 'няма го', 0), null)
  assert.equal(findQuote(page, ' - ', 0), null)
})

test('от няколко еднакви места се избира запомненото', () => {
  const page = 'вода и лед, вода и пара, вода'
  const second = page.indexOf('вода', 5)
  const start = normalize(page.slice(0, second)).text.length
  assert.deepEqual(findQuote(page, 'вода', start), [second, second + 4])
  assert.deepEqual(findQuote(page, 'вода', 0), [0, 4])
})

test('в подредения наново текст мястото се смята от абзаца', () => {
  // На страницата преди втория абзац има таблица с 500 букви, тук я няма.
  const shown = 'вода и лед' + 'вода и пара, вода'
  const places = [{ index: 0, at: 40 }, { index: 10, at: 550 }]
  assert.deepEqual(findQuote(shown, 'вода', 552, places), [10, 14])
  assert.deepEqual(findQuote(shown, 'вода', 560, places), [23, 27])
  assert.deepEqual(findQuote(shown, 'вода', 41, places), [0, 4])
})

test('препратката се вмъква на мястото на курсора', () => {
  assert.deepEqual(insertMarker('', 0, 1), { body: '[1] ', cursor: 4 })
  assert.deepEqual(insertMarker('Важно.', 5, 2), { body: 'Важно [2].', cursor: 9 })
  assert.deepEqual(insertMarker('едно две', 4, 3), { body: 'едно [3] две', cursor: 8 })
  assert.equal(insertMarker('край', 999, 1).body, 'край [1] ')
})

test('номерата не се повтарят след изтриване', () => {
  assert.equal(nextNumber([]), 1)
  assert.equal(nextNumber([quote(1), quote(5)]), 6)
  assert.equal(removeMarker('[1] виж [1] и [11]', 1), 'виж и [11]')
})

test('само препратка с цитат става бутон', () => {
  const parts = splitBody('Виж [1] и [7].', [quote(1)])
  assert.deepEqual(parts, [{ text: 'Виж ' }, { quote: quote(1) }, { text: ' и ' }, { text: '[7]' }, { text: '.' }])
})

test('копираната бележка носи източниците', () => {
  const source = { title: 'Основи на химията', author: 'И. Петров', year: 2020 }
  assert.equal(
    noteAsText({ body: 'Важно [1]', quotes: [quote(1, 'Водата е съединение')] }, source),
    'Важно [1]\n\n[1] „Водата е съединение“ – И. Петров. Основи на химията, 2020, стр. 12',
  )
})
