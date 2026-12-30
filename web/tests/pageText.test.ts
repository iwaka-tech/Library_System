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

test('тирето остава, когато е част от думата', () => {
  const joined = (a: string, b: string) => buildParagraphs([line(a, 500), line(b, 488)], HEIGHT)[0]
  assert.equal(joined('It is API-', 'based and good'), 'It is API-based and good')
  assert.equal(joined('industrial roll-', 'to-roll printing'), 'industrial roll-to-roll printing')
  assert.equal(joined('levels of PM-', '10 particles'), 'levels of PM-10 particles')
  assert.equal(joined('две вещества са по-', 'леки от водата'), 'две вещества са по-леки от водата')
})

// Ред от поле до поле (50-350) и ред, навътре от него.
const full = (str: string, y: number, x = 50): TextPiece => ({ ...line(str, y, x), width: 350 - x })

test('източниците в литературата са отделни, макар че нямат празно място', () => {
  const text = buildParagraphs([
    full('12. Lange, C.: The information model: a semantic vocabulary', 500), line('for data exchange (2022)', 488, 64),
    full('13. Reiberg, A.: What is a data space. White paper 1, 2022', 476), full('14. Nagel, L.: Design principles for data spaces, technical', 464),
    line('report, 2021', 452, 64),
  ], HEIGHT)
  assert.deepEqual(text.map((t) => t.slice(0, 3)), ['12.', '13.', '14.'])
  assert.match(text[2], /technical report, 2021$/)
})

test('надпис под фигура и заглавие с номер не се сливат с текста', () => {
  assert.deepEqual(buildParagraphs([full('The rate depends on the temperature of the water.', 500), line('Fig. 3. The rate', 488)], HEIGHT).length, 2)
  const text = buildParagraphs([line('3.1. Основни понятия', 500), full('Разтворът е еднородна система от две или повече', 488), line('вещества.', 476)], HEIGHT)
  assert.deepEqual(text, ['3.1. Основни понятия', 'Разтворът е еднородна система от две или повече вещества.'])
})

test('източници без номер се познават по отстъпа', () => {
  const text = buildParagraphs([
    full('Петров, И. Основи на химията. Второ преработено издание', 500), line('София, 2020', 488, 64),
    full('Иванова, М. Органична химия за студенти от първи курс', 476), line('Пловдив, 2018', 464, 64),
  ], HEIGHT)
  assert.deepEqual(text.map((t) => t.split(',')[0]), ['Петров', 'Иванова'])
})

test('изречения на отделни редове са списък, а не абзац', () => {
  const rows = ['Измийте съдовете.', 'Премерете водата.', 'Добавете солта.'].map((l, i) => line(l, 500 - i * 14))
  assert.equal(buildParagraphs(rows, HEIGHT).length, 3)
  // И няколко далечни реда (титулна страница) не са един абзац.
  const title = ['Основи на химията', 'Мария Петрова', 'Второ издание', 'София'].map((l, i) => line(l, 500 - i * 60))
  assert.equal(buildParagraphs(title, HEIGHT).length, 4)
})

test('заглавие, дълго колкото реда, се познава по шрифта', () => {
  const heading = { ...full('Влияние на температурата върху разтворимостта на солите', 500), size: 10.8, font: 'bold' }
  const body = [full('На графиката е показано как се променя разтворимостта', 487), line('на калиевия нитрат.', 475)].map((p) => ({ ...p, font: 'text' }))
  assert.equal(buildParagraphs([heading, ...body], HEIGHT).length, 2)
})

test('един по-дълъг ред не къса абзаците под него', () => {
  const wide = { ...line('https://example.com/a/very/long/address', 540), width: 480 }
  const body = [full('Разтворът е еднородна система. Водата е разтворител.', 500), full('Солта се разтваря бързо, а захарта - по-бавно от нея', 488), { ...full('и само при разбъркване. Маслото не се разтваря.', 476), width: 288 }, line('То изплува отгоре.', 464)]
  assert.equal(buildParagraphs([wide, ...body], HEIGHT).length, 2)
})

test('индекс раздалечава редовете, но изречението е едно', () => {
  const rows = [full('Водата е най-разпространеният разтворител, а сярната', 500), full('киселина се смесва с нея във всякакви отношения и', 482), full('отделя много топлина при смесването, затова тя се', 470), full('налива винаги във водата, а не обратното, защото', 458), line('иначе пръска.', 446)]
  assert.equal(buildParagraphs(rows, HEIGHT).length, 1)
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
