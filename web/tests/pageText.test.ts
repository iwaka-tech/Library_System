// Тестове на извличането на текст (npm test). Вграденият в Node тестер -
// без допълнителни библиотеки.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { buildParagraphs, isCyrillic, speakable, splitSentences, type TextPiece } from '../src/lib/pageText.ts'

const HEIGHT = 660
// Ред с букви 10pt; y е от долния край нагоре.
const line = (str: string, y: number, x = 50, size = 10): TextPiece => ({ str, x, y, width: str.length * 5, size, eol: true })

test('редовете се събират в абзаци според разстоянието', () => {
  const text = buildParagraphs([line('First line', 500), line('second line.', 488), line('third.', 476), line('New paragraph.', 440)], HEIGHT)
  assert.deepEqual(text, ['First line second line. third.', 'New paragraph.'])
})

test('пренесена дума се слепва, а сложна дума пази тирето', () => {
  assert.deepEqual(buildParagraphs([line('hetero-', 500), line('geneous and high-', 488), line('fidelity', 476)], HEIGHT), [
    'heterogeneous and high-fidelity',
  ])
})

test('колонтитулът отпада, но първият ред на текста остава', () => {
  const body = [line('Body one', 600), line('body two.', 588), line('body three.', 576)]
  assert.deepEqual(buildParagraphs([line('Chapter name 13', 630), ...body], HEIGHT), ['Body one body two. body three.'])
  // Текст, който започва високо, без празно място под него, не е колонтитул.
  assert.match(buildParagraphs([line('Real text', 612), ...body], HEIGHT)[0], /^Real text/)
})

test('изречението продължава в следващата колона', () => {
  const left = [line('left one', 500), line('left two', 488), line('goes on', 476)]
  assert.deepEqual(buildParagraphs([...left, line('in the right column.', 500, 300)], HEIGHT), [
    'left one left two goes on in the right column.',
  ])
})

test('страница без думи е празна', () => {
  assert.deepEqual(buildParagraphs([line('12', 500), line('3.5', 488)], HEIGHT), [])
  assert.deepEqual(buildParagraphs([], HEIGHT), [])
})

test('съкращенията не са край на изречение', () => {
  assert.deepEqual(splitSentences('As in Fig. 6 it works. Yang et al. Agree with it.', 'en'), [
    'As in Fig. 6 it works.',
    'Yang et al. Agree with it.',
  ])
  assert.deepEqual(splitSentences('Вж. Таблица 2. Работи.', 'bg'), ['Вж. Таблица 2.', 'Работи.'])
})

test('много дълго изречение се дели при запетая, без да се губи текст', () => {
  const long = Array.from({ length: 12 }, (_, i) => `част номер ${i} от дългото изречение`).join(', ') + '.'
  const parts = splitSentences(long, 'bg')
  assert.ok(parts.length > 1 && parts.every((p) => p.length <= 260))
  assert.equal(parts.join(' '), long)
})

test('гласът прескача номерата на източници и адресите', () => {
  assert.equal(speakable('It works [27], see [1, 2] (https://example.com/a).'), 'It works, see.')
})

test('разпознава български текст', () => {
  assert.equal(isCyrillic(['Химията е наука за веществата (chemistry).']), true)
  assert.equal(isCyrillic(['Chemistry is a science.']), false)
})
