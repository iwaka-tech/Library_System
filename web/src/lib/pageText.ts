// Текстът на една PDF страница, подреден в абзаци - за превода, гласа и за
// четене с избран размер на шрифта (pageFlow.ts).
//
// PDF не пази абзаци, нито думи: само "нарисувай тези букви на това място".
// Тук от местата на парчетата се възстановяват редовете, а от разстоянията
// между редовете - абзаците. Правилата са приблизителни: при таблици и
// формули редът може да е странен, при обикновен текст е верен.
import type { PDFPageProxy } from 'pdfjs-dist'
import { normalize } from './quotes.ts'

export interface TextPiece {
  str: string
  x: number
  y: number // от долния край на страницата нагоре, както е в PDF
  width: number
  size: number // височина на буквите
  eol: boolean
  font?: string // номерът на шрифта в pdf.js
  at?: number // колко букви има преди него в страницата (вж. quotes.ts)
  gap?: number // празното място пред него в реда
}

export interface Line {
  text: string
  x0: number
  x1: number
  y: number
  size: number // на повечето букви в реда
  gap: number // най-широкото празно място вътре в реда (в таблица е голямо)
  pieces: TextPiece[]
}

export async function extractParagraphs(page: PDFPageProxy): Promise<string[]> {
  return buildParagraphs(await readPieces(page), page.getViewport({ scale: 1 }).height)
}

export async function readPieces(page: PDFPageProxy): Promise<TextPiece[]> {
  const content = await page.getTextContent()
  const { height, transform: t } = page.getViewport({ scale: 1 }) // [a, b, c, d, e, f]
  const pieces: TextPiece[] = []
  let at = 0
  for (const item of content.items) {
    if (!('str' in item)) continue
    const m = item.transform
    const before = at
    at += normalize(item.str).text.length
    // Обърнат настрани текст (надпис на ос, печат в полето) не е за четене.
    const right = t[0] * m[0] + t[2] * m[1]
    const down = t[1] * m[0] + t[3] * m[1]
    if (item.str.trim() && Math.abs(down) > Math.abs(right) * 0.1) continue
    pieces.push({
      str: item.str,
      x: t[0] * m[4] + t[2] * m[5] + t[4],
      y: height - (t[1] * m[4] + t[3] * m[5] + t[5]),
      width: item.width,
      size: item.height || Math.abs(m[3]),
      eol: item.hasEOL,
      font: item.fontName,
      at: before,
    })
  }
  return pieces
}

export function buildParagraphs(pieces: TextPiece[], pageHeight: number): string[] {
  return groupLines(dropRunningHeads(buildLines(pieces), pageHeight))
    .map((lines) => lines.map((l) => l.text).reduce(joinLines))
    // Само числа и знаци (номера на формули, оси на графики) не са за четене.
    .filter((p) => /\p{L}{2}/u.test(p))
}

// Знакът пред точка от списък или източник: "1.", "б)", "[12]", "•", "–".
export const MARKER = /^(?:[•▪◦‣●■□»·*–—-]|\(?\d{1,3}[.)]|\[\d{1,3}\]|\(?[a-zа-я]\))(?=\s)/i

// Надпис под фигура или над таблица: "Фиг. 3.1. ...", "Table 2. ...".
export const CAPTION = /^(фиг|табл|схема|графика|диаграма|снимка|карта|илюстрация|fig|table|scheme|chart|listing|algorithm|photo|plate)[\p{L}.]*\s*\d/iu

// Кои редове са един абзац.
export function groupLines(lines: Line[]): Line[][] {
  const gaps = lines.slice(1).map((l, i) => lines[i].y - l.y).filter((g) => g > 0).sort((a, b) => a - b)
  // (И при двоен интервал редовете са на под 2,6 букви един от друг.)
  const usualGap = Math.min(gaps[Math.floor(gaps.length / 2)] ?? 0, Math.max(0, ...lines.map((l) => l.size)) * 2.6)
  const edges = columnEdges(lines)
  const groups: Line[][] = []
  lines.forEach((line, i) => {
    const group = groups.at(-1)
    if (group && !startsParagraph(group, line, usualGap, edges[i - 1])) group.push(line)
    else groups.push([line])
  })
  // Щом всеки ред завършва с точка, това са отделни изречения - списък. При
  // дълги редове с еднакъв край е съвпадение.
  const isList = (g: Line[]) =>
    g.length > 2 &&
    g.every((l) => FINISHED.test(l.text)) &&
    !g.slice(0, -1).every((l) => l.x1 - l.x0 > l.size * 15 && Math.abs(l.x1 - g[0].x1) < 2)
  return groups.flatMap((g) => (isList(g) ? g.map((l) => [l]) : [g]))
}

const FINISHED = /[.!?:]["”»)]?$/

// Заглавие с номер: "3.1. Основни понятия".
export const SECTION = /^\d+(\.\d+)+\.?\s+\p{Lu}/u

function startsParagraph(group: Line[], line: Line, usualGap: number, edge: number): boolean {
  const prev = group[group.length - 1]
  const gap = prev.y - line.y
  const finished = FINISHED.test(prev.text)
  // Нова колона: редът е "по-горе" от предишния. Изречението продължава,
  // ако предишният ред не е завършил с точка.
  if (gap < -usualGap) return finished
  if (CAPTION.test(line.text) && finished) return true
  // Празно място между абзаците. (Редовете на голямо заглавие са по-раздалечени,
  // а индекс или формула раздалечава и редовете на едно изречение.)
  const goesOn = !finished && /^\p{Ll}/u.test(line.text)
  if (gap > Math.max(usualGap, Math.min(prev.size, line.size) * 1.25) * (goesOn ? 1.6 : 1.35)) return true
  // Друг размер = заглавие. Ако и шрифтът е друг, стига и малка разлика.
  const [was, is] = [fontOf(prev), fontOf(line)]
  if (Math.abs(line.size - prev.size) > prev.size * (was && is && was !== is ? 0.06 : 0.15)) return true
  // Отстъп на първия ред. (Под "1. ..." навътре е вторият ред на същата точка.)
  const item = group.length === 1 && MARKER.test(prev.text)
  if (finished && !item && line.x0 - prev.x0 > line.size * 0.8) return true
  // Висящ отстъп (списък, източници): вторият ред е навътре, а този пак
  // почва отляво като първия.
  const inside = line.x0 + line.size * 0.8
  if (group.length > 1 && group[1].x0 > inside && prev.x0 > inside && Math.abs(line.x0 - group[0].x0) < line.size * 0.3) return true
  // "14. ..." след "13. ...": следващият източник, макар редът над него да е пълен.
  if (item && Number(line.text.match(/^\D?(\d+)/)?.[1]) === Number(prev.text.match(/^\D?(\d+)/)?.[1]) + 1 && MARKER.test(line.text)) return true
  const onPurpose = endsEarly(group, line, edge)
  if (MARKER.test(line.text) && (finished || onPurpose || /^[•▪◦‣●■□]/.test(line.text))) return true
  // Къс ред, завършил с точка, е край на абзац; а ако се сменя и шрифтът -
  // заглавие, под което няма празно място.
  return onPurpose && (finished || was !== is || SECTION.test(prev.text))
}

// Дали последният ред е свършил нарочно (стих, адрес, край на абзац): първата
// дума от следващия е можела да се събере на него.
export function endsEarly(lines: Line[], next: Line, edge: number): boolean {
  const line = lines[lines.length - 1]
  if (/\p{L}-$/u.test(line.text)) return false // пренесена дума
  // Абзац, подравнен и отдясно, но по-тесен от другите (резюме, определение).
  // При къси редове (списък с имена) еднаквият край е съвпадение.
  if (line.x1 - line.x0 > line.size * 15 && [lines[lines.length - 2], next].some((l) => l && Math.abs(l.x1 - line.x1) < 2)) return false
  const letter = (next.x1 - next.x0) / next.text.length
  const word = next.text.split(' ')[0].length * letter
  return edge - line.x1 > word * 1.2 + line.size
}

// Докъде стига надясно колоната на всеки ред.
export function columnEdges(lines: Line[]): number[] {
  const sameStart = (a: Line, b: Line) => Math.abs(a.x0 - b.x0) < a.size * 3
  // Два дълги съседни реда, които свършват на едно място, показват края ѝ.
  const full = lines.filter(
    (l, i) =>
      l.gap < l.size * 1.6 &&
      l.x1 - l.x0 > l.size * 15 &&
      [lines[i - 1], lines[i + 1]].some((o) => o && Math.abs(o.x1 - l.x1) < 1.5 && sameStart(o, l)),
  )
  return lines.map((l) => {
    const margins = full.filter((f) => sameStart(l, f) && f.x1 > l.x1 - 2).map((f) => f.x1)
    if (margins.length) return Math.min(...margins)
    // Иначе - до най-дългия ред над или под него, но не и в съседната колона.
    let edge = l.x1
    for (const o of lines) if (o.x0 < l.x1 && o.x1 > edge) edge = o.x1
    for (const o of lines) if (o.x0 >= l.x1 && o.x0 - l.size < edge && Math.abs(o.y - l.y) < l.size * 1.5) edge = o.x0 - l.size
    return Math.max(edge, l.x1)
  })
}

// Шрифтът на целия ред ('' - смесен).
function fontOf(line: Line): string {
  const fonts = new Set(line.pieces.filter((p) => p.str.trim()).map((p) => p.font))
  return fonts.size === 1 ? ([...fonts][0] ?? '') : ''
}

export function buildLines(pieces: TextPiece[]): Line[] {
  const lines: Line[] = []
  let line: Line | null = null
  for (const p of pieces) {
    if (line && p.str && Math.abs(p.y - line.y) > Math.max(line.size, p.size) * 0.6) {
      lines.push(line)
      line = null
    }
    if (p.str.trim()) {
      if (!line) line = { text: p.str, x0: p.x, x1: p.x + p.width, y: p.y, size: p.size, gap: 0, pieces: [p] }
      else {
        // Между думите често няма знак за интервал, а само празно място.
        const empty = p.x - line.x1
        const space = empty > p.size * 0.15 && !line.text.endsWith(' ') && !p.str.startsWith(' ')
        // След номера на заглавие или точка от списък мястото винаги е широко.
        const gap = /^[\d.]*\s*$/.test(line.text) || MARKER.test(line.text.trim() + ' ') ? 0 : empty
        line.gap = Math.max(line.gap, gap)
        line.text += (space ? ' ' : '') + p.str
        line.x1 = p.x + p.width
        line.size = Math.max(line.size, p.size)
        line.pieces.push({ ...p, gap, str: (space ? ' ' : '') + p.str })
      }
    } else if (line && p.str && !line.text.endsWith(' ')) {
      line.text += ' '
      line.pieces.push({ ...p, str: ' ' })
    }
    if (p.eol && line) {
      lines.push(line)
      line = null
    }
  }
  if (line) lines.push(line)
  const rows: Line[] = []
  for (const l of lines.map((l) => ({ ...l, ...usualSize(l) }))) {
    // След дроб или степен PDF често продължава същия ред като нов.
    const row = rows.at(-1)
    if (row && Math.abs(row.y - l.y) < 0.5 && Math.abs(row.size - l.size) < 0.5 && Math.abs(l.x0 - row.x1) < l.size) {
      const space = l.x0 - row.x1 > l.size * 0.15 && !/\s$/.test(row.text)
      row.text += (space ? ' ' : '') + l.text
      row.x1 = l.x1
      row.gap = Math.max(row.gap, l.gap)
      row.pieces = [...row.pieces, ...(space ? [{ ...l.pieces[0], str: ` ${l.pieces[0].str}` }, ...l.pieces.slice(1)] : l.pieces)]
    } else rows.push(l)
  }
  return rows.map((l) => ({ ...l, text: l.text.replace(/\s+/g, ' ').trim() })).filter((l) => l.text)
}

// Размерът на повечето букви и тяхната височина: индексът в "H2O" или номерът
// на бележка под линия са по-малки и не са на реда.
function usualSize(line: Line): { size: number; y: number } {
  const letters = new Map<number, number>()
  for (const p of line.pieces) letters.set(p.size, (letters.get(p.size) ?? 0) + p.str.trim().length)
  const size = [...letters].reduce((a, b) => (b[1] > a[1] ? b : a))[0]
  return { size, y: line.pieces.find((p) => p.size === size)!.y }
}

// Маха колонтитулите (име на глава, номер на страница): къси редове в
// самия край на листа, отделени с празно място от текста.
export function dropRunningHeads(lines: Line[], pageHeight: number): Line[] {
  const top = lines.filter((l) => l.y > pageHeight * 0.92)
  const bottom = lines.filter((l) => l.y < pageHeight * 0.07)
  const body = lines.filter((l) => !top.includes(l) && !bottom.includes(l))
  if (!body.length) return lines
  const highest = Math.max(...body.map((l) => l.y))
  const lowest = Math.min(...body.map((l) => l.y))
  const isHead = (l: Line, distance: number) => l.text.length < 120 && distance > l.size * 1.8
  return lines.filter(
    (l) =>
      !(top.includes(l) && isHead(l, l.y - highest)) && !(bottom.includes(l) && isHead(l, lowest - l.y)),
  )
}

// Думи, които се пишат с тире и на един ред ("high-fidelity").
const KEEPS_HYPHEN = /(^|[\s(-])(self|high|low|real|non|well|cross|long|short|large|small|fine|end|state|open|user|cloud|edge|energy|cost|time|data|privacy|по|най|по-|научно)-$/i

export function joinLines(a: string, b: string): string {
  if (!/\p{L}-$/u.test(a)) return `${a} ${b}`
  // "hetero-" + "geneous" -> "heterogeneous" (пренасяне на нов ред). Но
  // "roll-" + "to-roll", "API-" + "based" и "PM-" + "10" са си с тире.
  if (/^\d/.test(b) || (/^\p{Ll}/u.test(b) && (KEEPS_HYPHEN.test(a) || /\p{Lu}-$/u.test(a) || /^\p{Ll}+-\p{Ll}/u.test(b)))) return a + b
  return /^\p{Ll}/u.test(b) ? a.slice(0, -1) + b : `${a} ${b}`
}

// Маркираният текст идва с нов ред след всеки ред от страницата.
export function cleanSelection(text: string): string {
  const lines = text
    .split(/\r?\n/)
    .map((l) => l.replace(/\s+/g, ' ').trim())
    .filter(Boolean)
  return lines.length ? lines.reduce(joinLines) : ''
}

// На български ли е текстът (повече кирилица, отколкото латиница).
export function isCyrillic(paragraphs: string[]): boolean {
  const text = paragraphs.join(' ')
  const cyrillic = text.match(/\p{Script=Cyrillic}/gu)?.length ?? 0
  const latin = text.match(/\p{Script=Latin}/gu)?.length ?? 0
  return cyrillic > latin
}

const ABBREVIATION =
  /(^|[\s([])(al|fig|figs|eq|sect|sec|tab|ref|refs|no|vol|vs|e\.g|i\.e|cf|dr|prof|mr|ms|mrs|фиг|табл|стр|напр|проф|др|т\.е|т\.н|г|гл|инж|доц|вж|ср)\.\s*$/i

// Разделя абзац на изречения - гласът говори изречение по изречение.
export function splitSentences(paragraph: string, lang: 'bg' | 'en'): string[] {
  const parts =
    'Segmenter' in Intl
      ? Array.from(new Intl.Segmenter(lang, { granularity: 'sentence' }).segment(paragraph), (s) => s.segment)
      : (paragraph.match(/[^.!?]+[.!?]*\s*/g) ?? [paragraph])
  const sentences: string[] = []
  for (const part of parts) {
    const last = sentences.at(-1)
    // "Fig. 6" и "Yang et al. show" не са край на изречение.
    if (last !== undefined && ABBREVIATION.test(last)) sentences[sentences.length - 1] = last + part
    else sentences.push(part)
  }
  return sentences.map((s) => s.trim()).filter(Boolean).flatMap(splitLong)
}

// Много дълго изречение се дели при запетая - иначе гласът би започнал да
// говори чак след като изчисли цялото.
const LONG = 260
function splitLong(sentence: string): string[] {
  if (sentence.length <= LONG) return [sentence]
  const middle = sentence.length / 2
  const commas = [...sentence.matchAll(/[;,:]\s/g)].map((m) => m.index + 1)
  const best = commas.sort((a, b) => Math.abs(a - middle) - Math.abs(b - middle))[0]
  if (!best || best < 60 || best > sentence.length - 60) return [sentence]
  return [sentence.slice(0, best), sentence.slice(best).trim()].flatMap(splitLong)
}

// Какво да се изговори: без номера на източници и адреси.
export function speakable(sentence: string): string {
  return sentence
    .replace(/\[[\d\s,;–-]+\]/g, '')
    .replace(/\(?(https?:\/\/|www\.)[^\s)]*[^\s).,;]\)?/g, '') // точката след адреса остава
    .replace(/\s+([.,;:!?])/g, '$1')
    .replace(/\s+/g, ' ')
    .trim()
}
