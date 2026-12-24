// Текстовете около „Питай библиотеката“ - без Svelte, за да се тестват сами.

// Толкова приема сървърът (InquiryRepository::MaxAboutLength).
const MAX_ABOUT = 300

// „Относно“ за книга или статия: „Заглавие“ - автор, година, DOI. Ако не се
// побира, се съкращава заглавието - по DOI статията пак се намира.
export function aboutText(title: string, ...details: (string | number)[]): string {
  const rest = details.filter(Boolean).join(', ').slice(0, MAX_ABOUT / 2)
  const room = MAX_ABOUT - rest.length - 5 // кавичките и тирето
  const name = title.trim() || 'Без заглавие'
  const short = name.length > room ? `${name.slice(0, room - 1).trimEnd()}…` : name
  return `„${short}“${rest ? ` – ${rest}` : ''}`
}

export interface TextPart {
  text: string
  url?: string
}

// Разделя текст на обикновени парчета и връзки. Само http(s): друго
// („javascript:…“) не бива да става за натискане.
export function splitLinks(text: string): TextPart[] {
  const parts: TextPart[] = []
  let at = 0
  for (const match of text.matchAll(/https?:\/\/[^\s<>"„“”]+/gi)) {
    // Точката накрая е на изречението, а не на адреса. Скобата - също, освен
    // ако се отваря вътре в него: https://…/Library_(computing)
    let url = match[0].replace(/[.,;:!?…'»]+$/, '')
    if (url.endsWith(')') && !url.includes('(')) url = url.slice(0, -1).replace(/[.,;:!?…]+$/, '')
    if (match.index > at) parts.push({ text: text.slice(at, match.index) })
    parts.push({ text: url, url })
    at = match.index + url.length
  }
  if (at < text.length) parts.push({ text: text.slice(at) })
  return parts
}

// "2026-12-24" -> "24.12.2026". Час няма нарочно (вж. sql/schema.sql).
export const dateBg = (iso: string) => iso.split('-').reverse().join('.')
