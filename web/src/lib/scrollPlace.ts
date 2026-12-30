// При друг размер на шрифта редовете се местят. За да не се губи мястото, се
// помни кой абзац е най-горе на екрана и каква част от него вече е скрита.
export interface ScrollPlace {
  block: Element
  part: number // 0 = началото му е най-горе, 0.5 = превъртян е до средата
}

// text: елементът, чиито деца са абзаците.
export function topBlock(scroller?: Element | null, text?: Element | null): ScrollPlace | null {
  if (!scroller || !text || scroller.scrollTop < 8) return null
  const top = scroller.getBoundingClientRect().top
  for (const block of text.children) {
    const at = block.getBoundingClientRect()
    if (at.bottom > top + 4) return { block, part: (top - at.top) / at.height }
  }
  return null
}

export function restorePlace(scroller?: Element | null, place?: ScrollPlace | null) {
  if (!scroller || !place?.block.isConnected) return
  const at = place.block.getBoundingClientRect()
  scroller.scrollTop += at.top + place.part * at.height - scroller.getBoundingClientRect().top
}
