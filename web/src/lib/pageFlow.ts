// Страницата, подредена наново за екрана - за да може да се избира размерът на
// шрифта.
//
// В PDF всяка буква стои на точно място: по-едри букви значи по-широка
// страница, която не се събира на екрана. Затова текстът се изважда и се
// пренарежда като в уебстраница. Правилото е: само сигурният текст се
// пренарежда. Всичко друго - схеми, таблици, формули, програмен код - остава
// картинка, изрязана от страницата, на мястото си между абзаците.
import { holds, Ink, near, union, type Box, type Spot } from './pageInk.ts'
import {
  buildLines,
  CAPTION,
  columnEdges,
  dropRunningHeads,
  endsEarly,
  groupLines,
  joinLines,
  MARKER,
  SECTION,
  type Line,
  type TextPiece,
} from './pageText.ts'

// Как изглеждат буквите на един шрифт.
export interface Look {
  bold: boolean
  italic: boolean
  mono: boolean // като на пишеща машина - програмен код
  math: boolean // за формули
  scan: boolean // невидим текст, разпознат от снимка на страницата
}

// Парче текст с еднакъв вид.
export interface Run {
  text: string
  bold?: boolean
  italic?: boolean
  mono?: boolean
  rise?: 'sup' | 'sub' // степен или индекс: H2O
}

export interface TextBlock {
  kind: 'text'
  runs: Run[]
  at: number // колко букви има преди него в страницата (за цитатите, вж. quotes.ts)
  y: number // горният му край, в точки от горе - за мястото между двата изгледа
  scale: number // размер спрямо основния текст (заглавията са по-едри)
  heading: boolean
  item: boolean // точка от списък или източник
}

export interface PictureBlock {
  kind: 'picture'
  box: Box
  size: number // размерът на основния текст в точки - картинката расте с шрифта
}

export type Block = TextBlock | PictureBlock

export interface PageSource {
  pieces: TextPiece[]
  looks: Map<string, Look> // по номера на шрифта
  ink: Ink
  photos?: Box[] // къде са снимките (растерните изображения) на страницата
  width: number
  height: number
}

export function layoutPage({ pieces, looks, ink, photos = [], width, height }: PageSource): Block[] {
  const all = buildLines(pieces)
  const lines = dropRunningHeads(all, height)
  let size = usualSize(lines)
  // При снимана книга размерът на буквите е измерен за всеки ред и подскача.
  if ([...looks.values()].some((look) => look.scan))
    for (const l of all) if (l.size < size * 1.35) l.size = size
  const odd = findOdd(lines, looks)
  const boxOf = (l: Line): Box => ({ x0: l.x0, x1: l.x1, y0: height - l.y - l.size * 0.9, y1: height - l.y + l.size * 0.3 })
  // Номерът на формула се разтяга до нея, за да са една картинка.
  const oddBox = (l: Line): Box => {
    const formula = [...odd].filter((o) => isNumberOf(l, o))
    return formula.length ? { ...boxOf(l), x0: Math.max(...formula.map((o) => o.x1)) } : boxOf(l)
  }

  const rules = ink.rules(width * 0.3).filter((r) => r.y0 > height * 0.08 && r.y1 < height * 0.92)
  const sides = ink.rules(size * 2.5, true)
  const erase = (l: Line) => {
    for (const p of l.pieces) ink.erase({ x0: p.x - 1, x1: p.x + p.width + 1, y0: height - p.y - p.size, y1: height - p.y + p.size * 0.35 })
  }
  for (const l of all) if (!odd.has(l)) erase(l)
  for (const box of [...[...odd].map(oddBox), ...sides]) ink.fill(box)
  // Буква от надписа точно над отвесна линия я "удължава" нагоре.
  for (const l of lines) if (CAPTION.test(l.text)) erase(l)
  for (const box of rules) ink.fill(box)

  const normal = lines.filter((l) => !odd.has(l))
  let groups = groupLines(normal)
  const flowing = groups.filter(isFlowing).flat().map(boxOf)
  // Корица или снимана страница без разпознат текст: цялата е една картинка.
  const area = width * height
  const covered = photos.some((p) => (p.x1 - p.x0) * (p.y1 - p.y0) > area * 0.6)
  if (!lines.some((l) => words(l.text)) || (covered && !flowing.length)) {
    const drawn = ink.spots()
    if (!drawn.length) return []
    const box = drawn.reduce<Box>(union, drawn[0])
    return [{ kind: 'picture', box: within({ x0: box.x0 - 6, y0: box.y0 - 6, x1: box.x1 + 6, y1: box.y1 + 6 }, width, height), size }]
  }
  // Снимка на цялата страница е сканирана книга - текстът е върху нея.
  const parts = photos.filter((p) => (p.x1 - p.x0) * (p.y1 - p.y0) < area * 0.6 && !flowing.some((t) => holds(p, t)))
  const page: Drawn = {
    ink,
    // Линия със страна в двата края е част от рамка - тя е едно петно и без това.
    rules: rules.filter((r) => ![r.x0, r.x1].every((x) => sides.some((s) => near(s, { ...r, x0: x, x1: x }, 3)))),
    photos: parts,
    lines: normal.map(boxOf),
    captions: normal.filter((l) => CAPTION.test(l.text)).map(boxOf),
    odd: [...odd].map(oddBox),
    flowing,
    size,
    area,
  }
  let pictures = findPictures(page).filter((p) => !isEdge(p, width, height, lines.map(boxOf)))

  // Надписите до фигура (оси, легенда) са част от нея. Късо изречение, което
  // почва от началото на колоната ("Изчислява се така:"), не е надпис.
  const isLabel = (group: Line[]) => {
    if (isFlowing(group) || CAPTION.test(group[0].text) || isHeading(group, looks, size)) return false
    const left = Math.min(...flowing.filter((t) => t.x0 < group[0].x1 && t.x1 > group[0].x0).map((t) => t.x0))
    return words(group[0].text) < 2 || Math.abs(group[0].x0 - left) > size * 0.5
  }
  for (let grown = true; grown; ) {
    grown = false
    for (const group of groups.filter(isLabel)) {
      const box = group.map(boxOf).reduce(union)
      const at = pictures.findIndex((p) => p.y1 - p.y0 > size * 2.5 && p.x1 - p.x0 > size * 4 && near(p, box, size))
      if (at < 0) continue
      pictures[at] = union(pictures[at], box)
      groups = groups.filter((g) => g !== group)
      grown = true
    }
  }
  // Ред, който е вътре, влиза целият - и с номера си отпред, ако е от програма.
  const pieceBox = (p: TextPiece): Box => ({ x0: p.x, x1: p.x + p.width, y0: height - p.y - p.size * 0.9, y1: height - p.y + p.size * 0.3 })
  pictures = merge(pictures, 0, [])
  groups = groups.map((g) =>
    g.filter((l) => {
      const at = pictures.findIndex((p) => holds(p, boxOf(l)) || l.pieces.some((piece) => piece.str.trim() && holds(p, pieceBox(piece))))
      if (at >= 0) pictures[at] = union(pictures[at], boxOf(l))
      return at < 0
    }),
  )
  groups = groups.filter((g) => g.length)
  pictures = merge(pictures, 0, [])
  pictures = pictures.map((p) => frame(p, groups.flat().map(boxOf))).filter((p) => p.y1 - p.y0 > size * 0.8)

  // Буквите в таблиците често са по-дребни - меродавен е останалият текст.
  if (groups.length) size = usualSize(groups.flat())
  const edges = new Map(columnEdges(lines).map((edge, i) => [lines[i], edge]))
  const boxes = groups.map((g) => g.map(boxOf).reduce(union))
  const blocks: Block[] = groups.map((g, i) => textBlock(g, looks, size, edges, boxes[i].y0))
  // Картинката отива след текста, който е точно над нея.
  const places = pictures.map((p) => ({ picture: p, after: placeOf(p, boxes) }))
  places.sort((a, b) => b.after - a.after || b.picture.y0 - a.picture.y0 || b.picture.x0 - a.picture.x0)
  for (const { picture, after } of places) blocks.splice(after + 1, 0, { kind: 'picture', box: within(picture, width, height), size })
  return blocks
}

const within = (p: Box, width: number, height: number): Box => ({
  x0: Math.max(p.x0, 0),
  y0: Math.max(p.y0, 0),
  x1: Math.min(p.x1, width),
  y1: Math.min(p.y1, height),
})

const words = (text: string) => text.match(/\p{L}{3,}/gu)?.length ?? 0

// Размерът, с който са повечето букви на страницата.
function usualSize(lines: Line[]): number {
  const letters = new Map<number, number>()
  for (const l of lines) {
    const size = Math.round(l.size * 2) / 2
    letters.set(size, (letters.get(size) ?? 0) + l.text.length)
  }
  return letters.size ? [...letters].reduce((a, b) => (b[1] > a[1] ? b : a))[0] : 11
}

// "(3.1)" в края на реда е номерът на формулата, макар да е далеч от нея.
const isNumberOf = (l: Line, formula: Line) =>
  /^\([\d.–-]+[a-zа-я]?\)$/i.test(l.text) && formula !== l && formula.x1 <= l.x0 && Math.abs(formula.y - l.y) < l.size * 2

// Редовете, които не са обикновен текст: от таблица, формула или програма.
function findOdd(lines: Line[], looks: Map<string, Look>): Set<Line> {
  const odd = new Set<Line>()
  const share = (l: Line, look: 'mono' | 'math') => {
    const letters = (pieces: TextPiece[]) => pieces.reduce((n, p) => n + p.str.replace(/\s/g, '').length, 0)
    return letters(l.pieces.filter((p) => looks.get(p.font ?? '')?.[look])) / letters(l.pieces)
  }
  const isCode = (l?: Line) => !!l && share(l, 'mono') > 0.9 && !/\S@\S|^https?:/.test(l.text)
  lines.forEach((l, i) => {
    if (l.gap > l.size * 1.6 && !DOTS_ROW.test(l.text)) odd.add(l) // клетките на един ред
    if (isCode(l) && (isCode(lines[i - 1]) || isCode(lines[i + 1]))) odd.add(l)
    // Формула на отделен ред е навътре от текста над и под нея.
    const left = Math.min(...lines.filter((o) => o.x0 < l.x1 && o.x1 > l.x0 && words(o.text) > 4).map((o) => o.x0))
    if (share(l, 'math') > 0.25 && words(l.text) < 2 && l.x0 - left > l.size * 1.5) odd.add(l)
    // Дроб: след знаменателя редът се връща малко нагоре. В текст не се случва.
    const next = lines[i + 1]
    const back = next ? next.y - l.y : 0
    if (back > l.size * 0.3 && back < l.size * 1.6 && words(l.text) < 2 && words(next.text) < 2) odd.add(l).add(next)
  })
  // Само един ред с широко празно място, и то едно, е текст ("Октомври 2026 г.
  // ..... подпис"), а не таблица.
  for (const l of [...odd]) {
    const wide = l.pieces.filter((p) => (p.gap ?? 0) > l.size * 1.6).length
    const alone = ![...odd].some((o) => o !== l && Math.abs(o.y - l.y) < l.size * 2.5)
    if (wide === 1 && alone && words(l.text) > 1 && !isCode(l)) odd.delete(l)
  }
  // Останалите части на същата формула и скобите от програмата.
  for (const l of lines) {
    const beside = (o: Line) => Math.abs(o.y - l.y) < l.size * (isCode(o) ? 1.8 : 1.1) && o.x0 - l.x1 < l.size * 3 && l.x0 - o.x1 < l.size * 3
    if (words(l.text) < 2 && [...odd].some((o) => beside(o) || isNumberOf(l, o))) odd.add(l)
  }
  return odd
}

// Сигурен текст: цели изречения, а не надпис или клетка.
function isFlowing(group: Line[]): boolean {
  const count = words(group.map((l) => l.text).join(' '))
  return count >= 6 || (group.length > 1 && count / group.length >= 3)
}

function isHeading(group: Line[], looks: Map<string, Look>, size: number): boolean {
  const text = group.map((l) => l.text).join(' ')
  if (CAPTION.test(text)) return false
  if (text.length > 200 || !/\p{L}/u.test(text)) return false
  if (group[0].size > size * 1.12) return true
  if (group.length === 1 && SECTION.test(text) && !/[.,;:]$/.test(text)) return true
  const bold = group.every((l) => l.pieces.every((p) => !p.str.trim() || looks.get(p.font ?? '')?.bold))
  return bold && text.length < 120 && !/[.,;]$/.test(text)
}

interface Drawn {
  ink: Ink
  rules: Box[] // дългите хоризонтални линии
  photos: Box[]
  lines: Box[] // редовете с обикновен текст
  captions: Box[] // тези от тях, които са надписи на фигури и таблици
  odd: Box[] // останалите редове
  flowing: Box[] // редовете със сигурен текст
  size: number
  area: number // на цялата страница
}

function findPictures(page: Drawn): Box[] {
  const { ink, photos, lines, odd, flowing, size, area } = page
  const all = ink.spots()
  const spots = all.filter((s) => {
    if (odd.some((o) => near(s, o, 0))) return true
    const [w, h] = [s.x1 - s.x0, s.y1 - s.y0]
    if (Math.max(w, h) < size) return false // прашинка, част от буква
    // Иконка между думите на реда (или две, една под друга).
    const inRow = (y: number) => lines.some((l) => y > l.y0 && y < l.y1 && s.x0 < l.x1 + size * 2 && s.x1 > l.x0 - size * 2)
    if (w < size * 3 && h < size * 3 && inRow(s.y0 + h / 4) && inRow(s.y1 - h / 4)) return false
    // Рамката с код или заявки (редовете са накъсани) остава картинка.
    if (w * h < area * 0.5 && isRagged(s, lines)) return true
    return !surrounds(ink, s, flowing)
  })
  // В самата снимка може да има празни места - тя пак е едно цяло.
  const whole = photos.filter((p) => p.x1 - p.x0 > size * 3 && p.y1 - p.y0 > size * 1.6 && all.some((s) => holds(p, s)))
  // Части на едно нещо са на по-малко от ред разстояние.
  return merge([...ruled(page), ...whole, ...spots], size * 1.1, flowing).filter(
    (p) => odd.some((o) => holds(p, o)) || (p.y1 - p.y0 > size * 1.2 && p.x1 - p.x0 > size * 1.2),
  )
}

// Малко поле около картинката, но без да се вижда от съседните редове.
function frame(p: Box, lines: Box[]): Box {
  const beside = lines.filter((l) => l.x0 < p.x1 && l.x1 > p.x0)
  const above = Math.max(...beside.filter((l) => l.y0 + l.y1 < p.y0 + p.y1).map((l) => l.y1))
  const below = Math.min(...beside.filter((l) => l.y0 + l.y1 > p.y0 + p.y1).map((l) => l.y0))
  return { x0: p.x0 - 3, x1: p.x1 + 3, y0: Math.max(p.y0 - 3, above), y1: Math.min(p.y1 + 3, below) }
}

// Таблица или алгоритъм само с хоризонтални линии: каквото е между няколко
// еднакво дълги линии и не е абзац, е едно цяло.
function ruled({ rules, lines, captions, odd, size }: Drawn): Box[] {
  const found: Box[] = []
  const rows = (box: Box) => [...lines, ...odd].filter((l) => holds(box, l)).length
  for (let left = rules; left.length; ) {
    const same = left.filter((r) => Math.abs(r.x0 - left[0].x0) < 6 && Math.abs(r.x1 - left[0].x1) < 6)
    left = left.filter((r) => !same.includes(r))
    let whole = same[0]
    for (const rule of same.slice(1)) {
      const between = union({ ...whole, y0: whole.y1 }, rule)
      // В таблица има линия под всеки ред или през ред-два. Повече накъсани
      // редове са от таблица (има клетки) или от нещо с надпис: "Алгоритъм 1".
      const dense = rows(between) < 3 && between.y1 - between.y0 < size * 5
      // След надпис почва друго.
      const named = odd.some((o) => holds(between, o)) || captions.some((c) => near(whole, c, size * 2.5))
      const other = captions.some((c) => holds(between, c))
      if (!other && ((dense && same.length > 2) || (named && isRagged(between, lines, odd)))) whole = union(whole, rule)
      else {
        if (rows(whole) > 1) found.push(whole)
        whole = rule
      }
    }
    if (rows(whole) > 1) found.push(whole)
  }
  return found
}

// Накъсани редове: малко от тях са от единия край до другия. (В абзац - почти
// всички.)
function isRagged(box: Box, lines: Box[], odd: Box[] = []): boolean {
  const inside = lines.filter((l) => holds(box, l))
  const margin = (box.x1 - box.x0) * 0.1
  const full = inside.filter((l) => l.x0 < box.x0 + margin && l.x1 > box.x1 - margin).length
  const count = inside.length + odd.filter((o) => holds(box, o)).length
  return count > (odd.length ? 1 : 3) && full < count * 0.4
}

// Рамка или фон около текст (определение в каре, снимана страница с масата
// около нея): такова петно не е картинка. В таблица обаче има линии и МЕЖДУ
// редовете.
function surrounds(ink: Ink, spot: Spot, text: Box[]): boolean {
  const inside = text.filter((t) => holds(spot, t))
  if (!inside.length) return false
  const share = ink.share(spot, inside.reduce(union))
  return share < 0.04 || share > 0.6
}

// Събира близките правоъгълници, но без да погълне абзац между тях.
function merge(boxes: Box[], distance: number, text: Box[]): Box[] {
  const result: Box[] = []
  for (const box of boxes) {
    let whole = { x0: box.x0, y0: box.y0, x1: box.x1, y1: box.y1 }
    for (let i = 0; i < result.length; ) {
      const both = union(whole, result[i])
      const swallowed = text.filter((t) => holds(both, t) && !holds(whole, t) && !holds(result[i], t))
      if (near(whole, result[i], distance) && swallowed.length < 2) {
        whole = both
        result.splice(i, 1)
        i = 0
      } else i++
    }
    result.push(whole)
  }
  return result
}

// Украса в края на листа (линия под колонтитула, печат, номер) - като
// колонтитулите не е за четене. Същото е и ивица от масата около снимана книга.
function isEdge(p: Box, width: number, height: number, text: Box[]): boolean {
  if (!text.length) return false
  const [w, h] = [p.x1 - p.x0, p.y1 - p.y0]
  if (h < height * 0.06 && (p.y1 < height * 0.08 || p.y0 > height * 0.92)) return true
  const all = text.reduce(union)
  if (p.x1 < all.x0 || p.x0 > all.x1) return w < width * 0.06 || h > height * 0.85
  return (p.y1 < all.y0 || p.y0 > all.y1) && w > width * 0.95 && h < height * 0.3
}

// След кой абзац да се сложи картинката (-1 = преди всички).
function placeOf(p: Box, boxes: Box[]): number {
  const beside = boxes.map((b, i) => ({ b, i })).filter(({ b }) => b.x0 < p.x1 && b.x1 > p.x0)
  const middle = (p.y0 + p.y1) / 2
  const above = beside.filter(({ b }) => (b.y0 + b.y1) / 2 < middle).sort((a, b) => b.b.y1 - a.b.y1)[0]
  if (above) return above.i
  const below = beside.sort((a, b) => a.b.y0 - b.b.y0)[0]
  if (below && below.b.y0 - p.y1 < 60) return below.i - 1
  // Няма текст в същата колона (значка в ъгъла): според височината.
  return boxes.findLastIndex((b) => (b.y0 + b.y1) / 2 < middle)
}

function textBlock(group: Line[], looks: Map<string, Look>, size: number, edges: Map<Line, number>, y: number): TextBlock {
  const heading = isHeading(group, looks, size)
  const runs: Run[] = []
  const early = group.map((line, i) => i > 0 && endsEarly(group.slice(0, i), line, edges.get(group[i - 1]) ?? 0))
  // Щом повечето редове свършват рано, всеки е сам за себе си (стих, списък с
  // имена). Същото е, ако всички завършват с число: азбучен показалец.
  const verse = (group.length > 2 && early.filter(Boolean).length >= (group.length - 1) / 2) || group.every((l) => /\d$/.test(l.text))
  group.forEach((line, i) => {
    const prev = group[i - 1]
    const last = runs[runs.length - 1]
    if (prev && last) {
      // Съдържание: след номера на страницата почва нов ред.
      const newLine = !heading && (DOTS_ROW.test(prev.text) || early[i] || verse)
      const joined = joinLines(last.text, line.text)
      if (joined.startsWith(`${last.text} `)) last.text += newLine ? '\n' : ' '
      else if (!joined.startsWith(last.text)) last.text = last.text.slice(0, -1) // тирето на пренесена дума
    }
    addLine(runs, line, looks, heading)
  })
  for (const run of runs) run.text = run.text.replace(/(?:(?:\s*\.){4,}|(?:\s+\.){3,})[ \t]*/g, ' … ')
  return {
    kind: 'text',
    runs,
    at: group[0].pieces[0].at ?? 0,
    y,
    // Само заглавията са по-едри: иначе и дребният текст е с избрания размер.
    scale: heading ? Math.round(Math.min(Math.max(group[0].size / size, 1), 1.6) * 20) / 20 : 1,
    heading,
    item: !heading && MARKER.test(group[0].text),
  }
}

// Ред от съдържание: "Увод . . . . . 5".
const DOTS_ROW = /(?:(?:\s*\.){4,}|(?:\s+\.){3,})\s*[\divxlc]+$/i

function addLine(runs: Run[], line: Line, looks: Map<string, Look>, heading: boolean) {
  const first = runs.length
  for (const [i, p] of line.pieces.entries()) {
    const look = looks.get(p.font ?? '')
    const up = p.size < line.size * 0.9 ? (p.y - line.y) / line.size : 0
    const run: Run = { text: p.str.replace(/\s+/g, ' ') }
    const prev = line.pieces.slice(0, i).findLast((o) => o.str.trim())
    const last = runs[runs.length - 1]
    // Широкото място в реда ("Октомври 2026 г.      Иван Иванов") става нов ред.
    if (last && prev && (p.gap ?? 0) > line.size * 1.6 && !DOTS_ROW.test(line.text)) {
      last.text = last.text.trimEnd() + (heading ? ' ' : '\n')
      run.text = run.text.trimStart()
    }
    if (look?.bold && !heading) run.bold = true
    if (look?.italic || (look?.math && /^\p{L}$/u.test(p.str.trim()))) run.italic = true
    if (look?.mono) run.mono = true
    if (up > 0.12) run.rise = 'sup'
    else if (up < -0.05) run.rise = 'sub'
    // Дроб: числителят и знаменателят са един под друг след знак или интервал.
    if (last && prev && run.rise === 'sub' && last.rise === 'sup' && p.x < prev.x + prev.width && /[\s=+−×·(-]$/.test(runs[runs.length - 2]?.text ?? ' ')) {
      delete last.rise
      last.text = `${last.text.trim()}/`
      delete run.rise
      run.text = run.text.trimStart()
    }
    if (/\s$/.test(last?.text ?? ' ')) run.text = run.text.trimStart()
    if (!run.text) continue
    if (last && (sameLook(last, run) || !run.text.trim())) last.text += run.text
    else runs.push(run)
  }
  const last = runs[runs.length - 1]
  if (last && runs.length >= first) last.text = last.text.trimEnd()
}

const sameLook = (a: Run, b: Run) => a.bold === b.bold && a.italic === b.italic && a.mono === b.mono && a.rise === b.rise
