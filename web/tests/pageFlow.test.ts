// Тестове на подредения наново текст (npm test). Страниците са измислени:
// редове на дадени места и няколко нарисувани правоъгълника.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { lookOf } from '../src/lib/fontLook.ts'
import { layoutPage, type Block, type Look } from '../src/lib/pageFlow.ts'
import { Ink, photoBoxes, type Box } from '../src/lib/pageInk.ts'
import type { TextPiece } from '../src/lib/pageText.ts'

const WIDTH = 400
const HEIGHT = 600
const looks = new Map<string, Look>([
  ['text', lookOf('ABCDEF+TimesNewRomanPSMT')],
  ['bold', lookOf('ABCDEF+TimesNewRomanPS-BoldMT')],
  ['italic', lookOf('ABCDEF+TimesNewRomanPS-ItalicMT')],
  ['code', lookOf('ABCDEF+CourierNewPSMT')],
  ['math', lookOf('ABCDEF+CambriaMath')],
  ['scan', lookOf('GlyphLessFont')],
])

// Парче текст; y е от горния край надолу, до долния край на буквите.
const at = (x: number, y: number, str: string, more: Partial<TextPiece> = {}): TextPiece => ({
  str, x, y: HEIGHT - y, width: str.length * 5, size: 10, eol: true, font: 'text', at: 0, ...more,
})
// Абзац от три реда: първите два са от поле до поле (40-360).
const paragraph = (y: number, more: Partial<TextPiece> = {}) => [
  at(40, y, 'Разтворът представлява еднородна система от няколко', { width: 320, ...more }),
  at(40, y + 12, 'вещества, които равномерно изпълват целия съд и', { width: 320, ...more }),
  at(40, y + 24, 'остават смесени задълго.', more),
]
const PARAGRAPH = 'Разтворът представлява еднородна система от няколко вещества, които равномерно изпълват целия съд и остават смесени задълго.'

const box = (x0: number, y0: number, x1: number, y1: number): Box => ({ x0, y0, x1, y1 })
const outline = (b: Box) => [
  box(b.x0, b.y0, b.x1, b.y0 + 1), box(b.x0, b.y1 - 1, b.x1, b.y1), box(b.x0, b.y0, b.x0 + 1, b.y1), box(b.x1 - 1, b.y0, b.x1, b.y1),
]

function layout(pieces: TextPiece[], drawn: Box[] = [], photos: Box[] = [], paper = 255): Block[] {
  const rgba = new Uint8ClampedArray(WIDTH * HEIGHT * 4).fill(paper)
  const fill = (b: Box) => {
    for (let y = Math.floor(b.y0); y < b.y1; y++)
      for (let x = Math.floor(b.x0); x < b.x1; x++) rgba.fill(0, (y * WIDTH + x) * 4, (y * WIDTH + x) * 4 + 3)
  }
  // И буквите са нарисувани на страницата - иначе не би се проверило, че се заличават.
  for (const p of pieces) for (let x = p.x; x < p.x + p.width; x += 3) fill(box(x, HEIGHT - p.y - p.size * 0.7, x + 1, HEIGHT - p.y))
  drawn.forEach(fill)
  return layoutPage({ pieces, looks, ink: new Ink(rgba, WIDTH, HEIGHT), photos, width: WIDTH, height: HEIGHT })
}

const show = (blocks: Block[]) =>
  blocks.map((b) => (b.kind === 'picture' ? 'картинка' : (b.heading ? '# ' : b.item ? '• ' : '') + b.runs.map((r) => r.text).join('')))
const pictures = (blocks: Block[]) => blocks.filter((b) => b.kind === 'picture').map((b) => b.box)
const covers = (big: Box, small: Box) => big.x0 <= small.x0 && big.y0 <= small.y0 && big.x1 >= small.x1 && big.y1 >= small.y1

test('графиката е картинка между абзаците, заедно с надписите по осите', () => {
  const curve = Array.from({ length: 40 }, (_, i) => box(100 + i * 5, 215 - i * 2, 106 + i * 5, 218 - i * 2))
  const axes = [box(100, 120, 101, 220), box(100, 219, 300, 220)]
  const blocks = layout(
    [...paragraph(60), at(80, 128, '100'), at(90, 220, '0'), at(170, 235, 'Градуси'), at(130, 258, 'Фиг. 1. Разтворимост'), ...paragraph(290)],
    [...axes, ...curve],
  )
  assert.deepEqual(show(blocks), [PARAGRAPH, 'картинка', 'Фиг. 1. Разтворимост', PARAGRAPH])
  assert.ok(covers(pictures(blocks)[0], box(80, 120, 300, 235)))
})

test('картинката е изрязана, без да се вижда от редовете над и под нея', () => {
  const [picture] = pictures(layout([...paragraph(60), ...paragraph(150)], [box(100, 88, 200, 138)]))
  assert.deepEqual(picture, box(97, 87, 203, 141))
})

test('надписите, написани върху дълга линия, не я режат на части', () => {
  const years = ['1878', '1885', '1908'].map((year, i) => at(80 + i * 110, 149, year))
  const blocks = layout([...paragraph(60), ...years, ...paragraph(200)], [box(56, 150, 345, 151), box(56, 130, 57, 151), box(344, 130, 345, 151)])
  assert.deepEqual(show(blocks), [PARAGRAPH, 'картинка', PARAGRAPH])
})

test('таблица без линии е една картинка', () => {
  const row = (y: number, cells: string[]) => cells.map((c, i) => at(40 + i * 120, y, c, { eol: i === cells.length - 1 }))
  const blocks = layout([
    ...paragraph(60), at(40, 110, 'Плътността е показана тук:'),
    ...row(130, ['Вещество', 'Плътност', 'Вид']), ...row(145, ['Вода', '1,00', 'течност']), ...row(160, ['Лед', '0,92', 'твърдо']),
    ...paragraph(190),
  ])
  assert.deepEqual(show(blocks), [PARAGRAPH, 'Плътността е показана тук:', 'картинка', PARAGRAPH])
  assert.ok(covers(pictures(blocks)[0], box(40, 122, 315, 160)))
})

test('таблица с хоризонтални линии е едно цяло, надписът ѝ е текст', () => {
  const cells = ['1. Колко са опитите?', '2. Каква е средната стойност?', '3. Къде е най-топло?', '4. Кога спира опитът?']
  const rows = cells.map((c, i) => at(60, 132 + i * 16, c))
  const rules = [118, 136, 152, 168, 184].map((y) => box(56, y, 340, y + 1))
  const blocks = layout([...paragraph(50), at(120, 108, 'Табл. 2. Въпроси'), ...rows, ...paragraph(220)], rules)
  assert.deepEqual(show(blocks), [PARAGRAPH, 'Табл. 2. Въпроси', 'картинка', PARAGRAPH])
  assert.ok(covers(pictures(blocks)[0], box(56, 118, 340, 185)))
})

test('две таблици една под друга са две, а надписът между тях е текст', () => {
  const table = (y: number) => ({
    cells: ['Вещество', 'Вода', 'Лед', 'Пара'].map((c, i) => at(60, y + 14 + i * 20, c)),
    rules: [0, 85].map((down) => box(56, y + down, 340, y + down + 1)),
  })
  const [first, second] = [table(120), table(240)]
  const blocks = layout(
    [...paragraph(50), at(56, 112, 'Табл. 1. Вещества'), ...first.cells, at(56, 232, 'Табл. 2. Състояния'), ...second.cells, ...paragraph(360)],
    [...first.rules, ...second.rules],
  )
  assert.deepEqual(show(blocks), [PARAGRAPH, 'Табл. 1. Вещества', 'картинка', 'Табл. 2. Състояния', 'картинка', PARAGRAPH])
})

test('дребните букви в голяма таблица не правят текста заглавие', () => {
  const small = { size: 7, eol: false, width: 60 }
  const rows = Array.from({ length: 14 }, (_, i) => [0, 1, 2].map((c) => at(40 + c * 120, 130 + i * 10, 'разтворимост', { ...small, eol: c === 2 }))).flat()
  const blocks = layout([...paragraph(60), ...rows, ...paragraph(300)])
  assert.deepEqual(show(blocks), [PARAGRAPH, 'картинка', PARAGRAPH])
  assert.ok(blocks[1].kind === 'picture' && blocks[1].size === 10)
})

test('надпис точно над рамката на таблица не влиза в нея', () => {
  // Чертите на буквите от надписа са точно над отвесната линия и я "удължават".
  const cells = ['Вода', 'Лед'].map((c, i) => at(50, 130 + i * 25, c))
  const blocks = layout([...paragraph(60), at(40, 108, 'Табл. 3. Вещества'), ...cells, ...paragraph(200)], outline(box(40, 110, 200, 170)))
  assert.deepEqual(show(blocks), [PARAGRAPH, 'Табл. 3. Вещества', 'картинка', PARAGRAPH])
})

test('каре с определение си е текст, а каре с програма - картинка', () => {
  const frame = outline(box(30, 100, 370, 150))
  assert.deepEqual(show(layout([...paragraph(60 - 20), ...paragraph(115), ...paragraph(190)], frame)), [PARAGRAPH, PARAGRAPH, PARAGRAPH])
  const query = ['MATCH (zone)', 'RETURN zone', 'MATCH (sensor) WHERE zone', 'RETURN sensor'].map((c, i) => at(40, 118 + i * 11, c))
  assert.deepEqual(show(layout([...paragraph(40), ...query, ...paragraph(190)], outline(box(30, 100, 370, 160)))), [PARAGRAPH, 'картинка', PARAGRAPH])
})

test('номерата на редовете остават при програмата', () => {
  const code = ['{', 'MATCH (sensor) WHERE zone', 'RETURN zone', 'MATCH (valve) WHERE zone', 'RETURN valve', '}', 'wait until done'].flatMap((c, i) => [
    at(30, 118 + i * 11, `${i + 1}`, { eol: false }), at(62, 118 + i * 11, c),
  ])
  const blocks = layout([...paragraph(40), ...code, ...paragraph(230)], outline(box(55, 100, 370, 194)))
  assert.deepEqual(show(blocks), [PARAGRAPH, 'картинка', PARAGRAPH])
  assert.ok(covers(pictures(blocks)[0], box(30, 100, 370, 194)))
})

test('формула на отделен ред е картинка с номера си', () => {
  const blocks = layout([...paragraph(60), at(150, 120, 'w = m + n', { font: 'math' }), at(335, 120.6, '(3.1)'), ...paragraph(150)])
  assert.deepEqual(show(blocks), [PARAGRAPH, 'картинка', PARAGRAPH])
  assert.ok(covers(pictures(blocks)[0], box(150, 112, 360, 120)))
})

test('дроб на отделен ред е картинка, макар и с обикновени букви', () => {
  const fraction = [at(160, 114, 'm + n'), at(170, 128, 'v'), at(192, 121, '= 5')]
  const blocks = layout([...paragraph(60), ...fraction, ...paragraph(155)], [box(158, 118, 187, 119)])
  assert.deepEqual(show(blocks), [PARAGRAPH, 'картинка', PARAGRAPH])
})

test('програмен код остава картинка, а дума от него в изречение - не', () => {
  const code = ['int main() {', '  return total;', '}'].map((c, i) => at(40, 120 + i * 11, c, { font: 'code' }))
  assert.deepEqual(show(layout([...paragraph(60), ...code, ...paragraph(170)])), [PARAGRAPH, 'картинка', PARAGRAPH])
  const [first, ...rest] = paragraph(60)
  const blocks = layout([{ ...first, eol: false, width: 290 }, at(335, 60, 'main', { font: 'code', width: 25 }), ...rest])
  assert.equal(pictures(blocks).length, 0)
  assert.ok(blocks[0].kind === 'text' && blocks[0].runs.some((r) => r.mono && r.text.trim() === 'main'))
})

test('в снимка може да има празно място - тя пак е една', () => {
  const [left, right] = [box(100, 120, 140, 200), box(240, 120, 280, 200)]
  assert.equal(pictures(layout([...paragraph(60), ...paragraph(230)], [left, right])).length, 2)
  assert.equal(pictures(layout([...paragraph(60), ...paragraph(230)], [left, right], [box(90, 110, 290, 210)])).length, 1)
})

test('две картинки до един абзац не го поглъщат', () => {
  const text = [at(170, 130, 'Разтворът е еднородна', { width: 190 }), at(170, 142, 'система от две или повече', { width: 190 }), at(170, 154, 'различни вещества.')]
  const blocks = layout([...paragraph(60), ...text, ...paragraph(300)], [box(40, 110, 150, 200), box(40, 205, 360, 270)])
  assert.equal(pictures(blocks).length, 2)
  assert.ok(show(blocks).includes('Разтворът е еднородна система от две или повече различни вещества.'))
})

test('украсата по края на листа и масата около снимана книга не са картинки', () => {
  const edges = [box(40, 15, 90, 40), box(0, 0, 14, HEIGHT)]
  assert.deepEqual(show(layout([...paragraph(100), ...paragraph(160)], edges)), [PARAGRAPH, PARAGRAPH])
})

test('страница без текст е една картинка, а празната - нищо', () => {
  const blocks = layout([at(200, 590, '7')], [box(50, 80, 150, 180), box(200, 300, 350, 500)])
  assert.deepEqual(show(blocks), ['картинка'])
  assert.ok(covers(pictures(blocks)[0], box(50, 80, 350, 500)))
  // Снимана страница, от която са разпознати само две думи.
  const photo = box(0, 0, WIDTH, HEIGHT)
  assert.deepEqual(show(layout([at(150, 500, 'Издателство Просвета', { font: 'scan' })], [box(50, 80, 350, 400)], [photo])), ['картинка'])
  assert.deepEqual(layout([]), [])
})

test('удебелено, курсив, индекс и степен се пазят', () => {
  const small = { size: 6.5, eol: false }
  const [block] = layout([
    at(40, 60, 'Водата (H', { eol: false }), at(85, 62, '2', { ...small, width: 4 }), at(89, 60, 'O) съдържа ', { eol: false, width: 55 }),
    at(144, 60, 'йони', { font: 'bold', eol: false, width: 20 }), at(166, 60, 'Na', { eol: false, width: 10 }), at(176, 56, '+', { ...small, width: 4 }),
    at(182, 60, 'и', { eol: false, width: 5 }), at(190, 60, 'много други', { font: 'italic' }),
  ])
  assert.ok(block.kind === 'text')
  assert.deepEqual(block.runs, [
    { text: 'Водата (H' }, { text: '2', rise: 'sub' }, { text: 'O) съдържа ' }, { text: 'йони', bold: true }, { text: ' Na' }, { text: '+', rise: 'sup' },
    { text: ' и' }, { text: ' много други', italic: true },
  ])
})

test('дробта в изречение се пише с наклонена черта', () => {
  // pdf.js започва нов ред след числителя, макар че редът е същият.
  const [block] = layout([
    at(40, 60, 'Шумът се променя по закона n = ', { eol: false, width: 155 }), at(197, 56, 'a', { size: 7, width: 5 }),
    at(196, 64, 'm', { size: 7, width: 7, eol: false }), at(205, 60, '+ b, където a е константа', { width: 125 }),
  ])
  assert.deepEqual(show([block]), ['Шумът се променя по закона n = a/m + b, където a е константа'])
})

test('заглавията се познават по размера, шрифта или номера', () => {
  const blocks = layout([
    at(40, 60, 'Глава 3. Разтвори', { size: 16, width: 140 }), at(40, 90, 'Основни понятия', { font: 'bold' }), ...paragraph(106), ...paragraph(160),
  ])
  assert.deepEqual(show(blocks), ['# Глава 3. Разтвори', '# Основни понятия', PARAGRAPH, PARAGRAPH])
  assert.deepEqual(blocks.map((b) => b.kind === 'text' && b.scale), [1.6, 1, 1, 1])
})

test('при снимана книга размерът на буквите подскача, но текстът е еднакъв', () => {
  const [a, b, c] = paragraph(80, { font: 'scan' })
  const pieces = [at(40, 60, '3.1. Основни понятия', { font: 'scan', size: 12 }), { ...a, size: 11 }, { ...b, size: 8 }, { ...c, size: 10 }]
  const gray = 190 // хартията на снимката не е бяла
  assert.deepEqual(show(layout(pieces, [], [box(0, 0, WIDTH, HEIGHT)], gray)), ['# 3.1. Основни понятия', PARAGRAPH])
})

test('стихът и списъкът пазят редовете си', () => {
  const verse = ['Аз съм българче и силна', 'майка мене е родила,', 'с хубости, блага обилна', 'мойта родина е мила.'].map((l, i) => at(90, 120 + i * 12, l))
  const items = [
    at(40, 190, '1.', { eol: false }), at(75, 190, 'Налейте вода в чашата.'),
    at(40, 202, '2. Добавете солта и разбърквайте, докато се разтвори', { width: 320 }), at(52, 214, 'напълно.'),
    at(40, 226, '•', { eol: false }), at(75, 226, 'Филтрирайте разтвора.'),
  ]
  assert.deepEqual(show(layout([...paragraph(60), ...verse, ...items])), [
    PARAGRAPH,
    'Аз съм българче и силна\nмайка мене е родила,\nс хубости, блага обилна\nмойта родина е мила.',
    '• 1. Налейте вода в чашата.',
    '• 2. Добавете солта и разбърквайте, докато се разтвори напълно.',
    '• • Филтрирайте разтвора.',
  ])
})

test('съдържанието си остава ред по ред, без точките', () => {
  const dots = ' .'.repeat(20)
  const row = (y: number, str: string, width = 320) => at(40, y, str, { width })
  const rows = [row(60, `Увод${dots} 5`), row(72, 'Част първа', 50), row(84, `Разтвори и смеси${dots} 12`), row(96, `Литература${dots} 34`)]
  assert.deepEqual(show(layout(rows)), ['Увод … 5\nЧаст първа\nРазтвори и смеси … 12\nЛитература … 34'])
  // Някои програми оставят празно място преди номера.
  const apart = ['Увод', 'Разтвори'].flatMap((r, i) => [at(40, 60 + i * 12, r + dots, { eol: false, width: 200 }), at(340, 60 + i * 12, `${i + 5}`)])
  assert.deepEqual(show(layout([...apart, ...paragraph(120)])), ['Увод … 5\nРазтвори … 6', PARAGRAPH])
})

test('дата и подпис на един ред не са таблица', () => {
  const blocks = layout([...paragraph(60), at(40, 130, 'Стара Загора, октомври', { eol: false }), at(270, 130, 'Мария Петрова'), ...paragraph(170)])
  assert.deepEqual(show(blocks), [PARAGRAPH, 'Стара Загора, октомври\nМария Петрова', PARAGRAPH])
})

test('блокът помни мястото си в страницата', () => {
  const blocks = layout([...paragraph(60, { at: 17 }), ...paragraph(120, { at: 140 })])
  assert.deepEqual(blocks.map((b) => b.kind === 'text' && b.at), [17, 140])
  assert.deepEqual(blocks.map((b) => b.kind === 'text' && Math.round(b.y)), [51, 111])
})

test('видът на буквите се чете от името на шрифта', () => {
  const kinds = (name: string) => Object.entries(lookOf(name)).filter(([, on]) => on).map(([kind]) => kind)
  assert.deepEqual(kinds('ABCDEF+Arial-BoldItalicMT'), ['bold', 'italic'])
  assert.deepEqual(kinds('ABCDEF+SFBX1000'), ['bold']) // LaTeX
  assert.deepEqual(kinds('ABCDEF+CMMI10'), ['math'])
  assert.deepEqual(kinds('ABCDEF+SFTT0900'), ['mono'])
  assert.deepEqual(kinds('ABCDEF+Calibri'), [])
})

test('скъсана линия се намира цяла, а запълнено поле не е линия', () => {
  const rgba = new Uint8ClampedArray(200 * 50 * 4).fill(255)
  const fill = (b: Box) => { for (let y = b.y0; y < b.y1; y++) for (let x = b.x0; x < b.x1; x++) rgba.fill(0, (y * 200 + x) * 4, (y * 200 + x) * 4 + 3) }
  ;[box(10, 5, 90, 6), box(92, 5, 180, 6), box(10, 20, 180, 40)].forEach(fill)
  assert.deepEqual(new Ink(rgba, 200, 50).rules(100), [box(10, 5, 180, 6)])
})

test('местата на снимките се смятат от три ъгъла', () => {
  const [photo] = photoBoxes([0.25, 0.1, 0.25, 0.6, 0.75, 0.1], 400, 600)
  assert.deepEqual(photo, box(100, 60, 300, 360))
  // Завъртяна снимка: четвъртият ъгъл е по-навън от другите три.
  const turned = photoBoxes([0.5, 0.1, 0.25, 0.4, 0.75, 0.4, 0.25, 0.4, 0.5, 0.7, 0.5, 0.1], 400, 600)
  for (const p of turned) assert.deepEqual([p.x0, p.x1, p.y0, p.y1].map(Math.round), [100, 300, 60, 420])
  assert.deepEqual(photoBoxes([], 400, 600), [])
})
