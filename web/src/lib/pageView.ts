// Страницата като текст с избран размер на шрифта: абзаците (pageFlow.ts) и
// картинките, изрязани от нея. Работи само в браузъра - рисува с canvas.
import type { PDFPageProxy } from 'pdfjs-dist'
import { lookOf } from './fontLook.ts'
import { layoutPage, type Look, type PictureBlock, type TextBlock } from './pageFlow.ts'
import { Ink, photoBoxes, union, type Box } from './pageInk.ts'
import { readPieces } from './pageText.ts'

export interface Picture extends PictureBlock {
  canvas: HTMLCanvasElement
}

export interface PageView {
  page: number
  blocks: (TextBlock | Picture)[]
  scanned: boolean // текстът е разпознат от снимка - може да има грешки
}

const SHARP = 3 // пиксели на точка: остро и на телефон
const MOST_PIXELS = 9_000_000 // iPhone не рисува върху canvas над ~16 милиона

export async function readPage(page: PDFPageProxy): Promise<PageView> {
  const { width, height } = page.getViewport({ scale: 1 })
  const sheet: Box = { x0: 0, y0: 0, x1: Math.floor(width), y1: Math.floor(height) }
  // За да се намерят местата, стига страницата в малък размер (точка = пиксел).
  const small = await draw(page, sheet, 1)
  const pixels = small.getContext('2d')!.getImageData(0, 0, small.width, small.height)
  const pieces = await readPieces(page)
  const looks = new Map<string, Look>()
  for (const { font } of pieces) if (font && !looks.has(font)) looks.set(font, lookOf(fontName(page, font)))
  const blocks = layoutPage({
    pieces,
    looks,
    ink: new Ink(pixels.data, small.width, small.height),
    photos: photoBoxes(page.imageCoordinates ?? [], small.width, small.height),
    width: small.width,
    height: small.height,
  })

  // Наедро се рисува само частта с картинките, а повечето страници нямат.
  const boxes = blocks.filter((b) => b.kind === 'picture').map((b) => b.box)
  const part = boxes.length ? boxes.reduce(union) : null
  const scale = part ? Math.min(SHARP, Math.sqrt(MOST_PIXELS / ((part.x1 - part.x0) * (part.y1 - part.y0)))) : 1
  const large = part && (await draw(page, part, scale))
  return {
    page: page.pageNumber,
    blocks: blocks.map((b) => (b.kind === 'text' ? b : { ...b, canvas: cut(large!, part!, b.box, scale) })),
    scanned: [...looks.values()].some((look) => look.scan),
  }
}

// Рисува само правоъгълника box от страницата.
async function draw(page: PDFPageProxy, box: Box, scale: number): Promise<HTMLCanvasElement> {
  const canvas = document.createElement('canvas')
  canvas.width = Math.ceil((box.x1 - box.x0) * scale)
  canvas.height = Math.ceil((box.y1 - box.y0) * scale)
  const viewport = page.getViewport({ scale, offsetX: -box.x0 * scale, offsetY: -box.y0 * scale })
  await page.render({ canvas, viewport, recordImages: true }).promise
  return canvas
}

function cut(from: HTMLCanvasElement, part: Box, box: Box, scale: number): HTMLCanvasElement {
  const canvas = document.createElement('canvas')
  canvas.width = Math.round((box.x1 - box.x0) * scale)
  canvas.height = Math.round((box.y1 - box.y0) * scale)
  const [x, y] = [Math.round((box.x0 - part.x0) * scale), Math.round((box.y0 - part.y0) * scale)]
  canvas.getContext('2d')!.drawImage(from, -x, -y)
  return canvas
}

function fontName(page: PDFPageProxy, id: string): string {
  try {
    return page.commonObjs.get(id)?.name ?? ''
  } catch {
    return '' // шрифт, с който нищо не е нарисувано
  }
}
