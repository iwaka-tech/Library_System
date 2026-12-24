// Текстът на една PDF страница, подреден в абзаци - за превода и гласа.
//
// PDF не пази абзаци, нито думи: само "нарисувай тези букви на това място".
// Тук от местата на парчетата се възстановяват редовете, а от разстоянията
// между редовете - абзаците. Правилата са приблизителни: при таблици и
// формули редът може да е странен, при обикновен текст е верен.
import type { PDFPageProxy } from 'pdfjs-dist'

export interface TextPiece {
  str: string
  x: number
  y: number // от долния край на страницата нагоре, както е в PDF
  width: number
  size: number // височина на буквите
  eol: boolean
}

interface Line {
  text: string
  x0: number
  x1: number
  y: number
  size: number
}

export async function extractParagraphs(page: PDFPageProxy): Promise<string[]> {
  const content = await page.getTextContent()
  const pieces: TextPiece[] = []
  for (const item of content.items) {
    if (!('str' in item)) continue
    pieces.push({
      str: item.str,
      x: item.transform[4],
      y: item.transform[5],
      width: item.width,
      size: item.height || Math.abs(item.transform[3]),
      eol: item.hasEOL,
    })
  }
  return buildParagraphs(pieces, page.getViewport({ scale: 1 }).height)
}

export function buildParagraphs(pieces: TextPiece[], pageHeight: number): string[] {
  const lines = dropRunningHeads(buildLines(pieces), pageHeight)
  if (!lines.length) return []

  const gaps = lines.slice(1).map((l, i) => lines[i].y - l.y).filter((g) => g > 0).sort((a, b) => a - b)
  const usualGap = gaps[Math.floor(gaps.length / 2)] ?? lines[0].size * 1.2

  const paragraphs: string[] = []
  let text = lines[0].text
  for (let i = 1; i < lines.length; i++) {
    const prev = lines[i - 1]
    const line = lines[i]
    const gap = prev.y - line.y
    const finished = /[.!?:]["”»)]?$/.test(prev.text)
    // Нова колона: редът е "по-горе" от предишния. Изречението продължава,
    // ако предишният ред не е завършил с точка.
    const newColumn = gap < -usualGap
    const starts = newColumn
      ? finished
      : gap > usualGap * 1.35 || // празно място между абзаците
        Math.abs(line.size - prev.size) > prev.size * 0.15 || // друг размер = заглавие
        (finished && line.x0 - prev.x0 > line.size * 0.8) // отстъп на първия ред
    if (starts) {
      paragraphs.push(text)
      text = line.text
    } else {
      text = joinLines(text, line.text)
    }
  }
  paragraphs.push(text)
  // Само числа и знаци (номера на формули, оси на графики) не са за четене.
  return paragraphs.map((p) => p.trim()).filter((p) => /\p{L}{2}/u.test(p))
}

function buildLines(pieces: TextPiece[]): Line[] {
  const lines: Line[] = []
  let line: Line | null = null
  for (const p of pieces) {
    if (line && p.str && Math.abs(p.y - line.y) > Math.max(line.size, p.size) * 0.6) {
      lines.push(line)
      line = null
    }
    if (p.str.trim()) {
      if (!line) line = { text: p.str, x0: p.x, x1: p.x + p.width, y: p.y, size: p.size }
      else {
        // Между думите често няма знак за интервал, а само празно място.
        const space = p.x - line.x1 > p.size * 0.15 && !line.text.endsWith(' ') && !p.str.startsWith(' ')
        line.text += (space ? ' ' : '') + p.str
        line.x1 = p.x + p.width
        line.size = Math.max(line.size, p.size)
      }
    } else if (line && p.str && !line.text.endsWith(' ')) {
      line.text += ' '
    }
    if (p.eol && line) {
      lines.push(line)
      line = null
    }
  }
  if (line) lines.push(line)
  return lines
    .map((l) => ({ ...l, text: l.text.replace(/\s+/g, ' ').trim() }))
    .filter((l) => l.text)
}

// Маха колонтитулите (име на глава, номер на страница): къси редове в
// самия край на листа, отделени с празно място от текста.
function dropRunningHeads(lines: Line[], pageHeight: number): Line[] {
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
const KEEPS_HYPHEN = /(^|[\s(-])(self|high|low|real|non|well|cross|long|short|large|small|end|state|open|user|cloud|edge|energy|cost|time|data|по|най|по-|научно)-$/i

function joinLines(a: string, b: string): string {
  // "hetero-" + "geneous" -> "heterogeneous" (пренасяне на нов ред).
  if (/\p{L}-$/u.test(a) && /^\p{Ll}/u.test(b)) return KEEPS_HYPHEN.test(a) ? a + b : a.slice(0, -1) + b
  return `${a} ${b}`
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
