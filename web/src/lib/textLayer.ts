// Маркиране на текст върху страницата.
//
// pdf.js рисува страницата като КАРТИНКА (canvas) - в нея няма какво да се
// маркира. Затова отгоре се слага невидим слой с истински текст: всяко
// парче е <span> точно върху нарисуваните букви. Маркираш невидимия текст,
// а изглежда, че маркираш страницата.
import { TextLayer, type PageViewport, type PDFPageProxy } from 'pdfjs-dist'
import { findQuote, normalize, type Place } from './quotes'
import { cleanSelection } from './pageText'

export interface Picked {
  text: string
  start: number // колко букви има преди него в страницата (вж. quotes.ts)
  rect: DOMRect // мястото на екрана - за картата с бутоните
}

// Създава слоя в container. Връща update() за смяна на мащаба.
export async function buildTextLayer(page: PDFPageProxy, viewport: PageViewport, container: HTMLElement) {
  const layer = new TextLayer({ textContentSource: await page.getTextContent(), container, viewport })
  await layer.render()
  const end = document.createElement('div')
  end.className = 'endOfContent'
  container.append(end)
  return layer
}

// Между редовете няма <span>. Без помощ, щом мишката мине през такова
// място, браузърът маркира до края на страницата. Невидимият елемент
// endOfContent "лови" мишката там. (По TextLayerBuilder от pdf.js, Apache 2.0.)
export function steadySelection(container: HTMLElement): () => void {
  let previous: Range | null = null
  const end = () => container.querySelector<HTMLElement>('.endOfContent')

  const reset = () => {
    const e = end()
    if (e) {
      container.append(e)
      e.removeAttribute('style')
    }
    container.classList.remove('selecting')
  }
  const onDown = () => container.classList.add('selecting')
  const onChange = () => {
    const selection = document.getSelection()
    const e = end()
    if (!selection?.rangeCount || !e || !container.classList.contains('selecting')) return
    const range = selection.getRangeAt(0)
    if (range.collapsed || !range.intersectsNode(container)) return
    const movesStart =
      !!previous &&
      (range.compareBoundaryPoints(Range.END_TO_END, previous) === 0 ||
        range.compareBoundaryPoints(Range.START_TO_END, previous) === 0)
    previous = range.cloneRange()
    const node = movesStart ? range.startContainer : range.endContainer
    const span = (node instanceof Element ? node : node.parentElement)?.closest('.textLayer > span')
    if (!span || span.parentElement !== container) return
    e.style.width = container.style.width
    e.style.height = container.style.height
    e.style.userSelect = 'text'
    container.insertBefore(e, movesStart ? span : span.nextSibling)
  }
  container.addEventListener('mousedown', onDown)
  document.addEventListener('selectionchange', onChange)
  document.addEventListener('pointerup', reset)
  window.addEventListener('blur', reset)
  return () => {
    container.removeEventListener('mousedown', onDown)
    document.removeEventListener('selectionchange', onChange)
    document.removeEventListener('pointerup', reset)
    window.removeEventListener('blur', reset)
  }
}

// С мишка рядко се улучва точно краят на думата: "misunderstandin|gs".
// Маркираното се разширява до цели думи.
export function snapToWords(container: HTMLElement) {
  const selection = document.getSelection()
  if (!selection?.rangeCount || selection.isCollapsed) return
  const { startContainer, startOffset, endContainer, endOffset } = selection.getRangeAt(0)
  if (!container.contains(startContainer) || !container.contains(endContainer)) return
  const inWord = (text: string, i: number) => /[\p{L}\p{N}]/u.test(text[i] ?? '')
  let start = startOffset
  let end = endOffset
  if (startContainer instanceof Text && inWord(startContainer.data, start))
    while (inWord(startContainer.data, start - 1)) start--
  if (endContainer instanceof Text && inWord(endContainer.data, end - 1))
    while (inWord(endContainer.data, end)) end++
  if (start !== startOffset || end !== endOffset) selection.setBaseAndExtent(startContainer, start, endContainer, end)
}

export function readSelection(container: HTMLElement): Picked | null {
  const selection = document.getSelection()
  if (!selection?.rangeCount || selection.isCollapsed) return null
  const range = selection.getRangeAt(0)
  if (!container.contains(range.startContainer) && !container.contains(range.endContainer)) return null
  const text = cleanSelection(selection.toString())
  if (!/[\p{L}\p{N}]/u.test(text)) return null
  let start = 0
  if (container.contains(range.startContainer)) {
    // Абзацът от подредения наново текст помни колко букви има преди него.
    const block = blockOf(range.startContainer)
    const before = document.createRange()
    before.selectNodeContents(block ?? container)
    before.setEnd(range.startContainer, range.startOffset)
    start = Number(block?.dataset.at ?? 0) + normalize(before.toString()).text.length
  }
  return { text, start, rect: range.getBoundingClientRect() }
}

const blockOf = (node: Node) => (node instanceof Element ? node : node.parentElement)?.closest<HTMLElement>('[data-at]')

// Цитат -> място в слоя или в подредения наново текст (null, ако го няма).
export function quoteRange(container: HTMLElement, quote: string, start: number): Range | null {
  const nodes: Text[] = []
  const places: Place[] = []
  let length = 0
  let last: HTMLElement | null | undefined
  const walker = document.createTreeWalker(container, NodeFilter.SHOW_TEXT)
  while (walker.nextNode()) {
    const node = walker.currentNode as Text
    const block = blockOf(node)
    if (block && block !== last) places.push({ index: length, at: Number(block.dataset.at) })
    last = block
    nodes.push(node)
    length += node.length
  }
  const found = findQuote(nodes.map((n) => n.data).join(''), quote, start, places)
  if (!found) return null
  const range = document.createRange()
  let offset = 0
  for (const node of nodes) {
    const next = offset + node.length
    if (found[0] >= offset && found[0] < next) range.setStart(node, found[0] - offset)
    if (found[1] > offset && found[1] <= next) {
      range.setEnd(node, found[1] - offset)
      return range
    }
    offset = next
  }
  return null
}

// Оцветяване без промяна на страницата (CSS Custom Highlight API); цветът е
// в app.css: ::highlight(quote). Стар браузър просто не оцветява.
export function paint(name: string, ranges: Range[]) {
  if (!('highlights' in CSS)) return
  if (ranges.length) CSS.highlights.set(name, new Highlight(...ranges))
  else CSS.highlights.delete(name)
}
