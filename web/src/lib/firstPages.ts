// Текстът на първите страници на книгата - за резюме, когато в интернет няма
// нищо за нея. Там са заглавието, съдържанието и предговорът.
import { myBooks } from './myBooks.svelte'
import { extractParagraphs } from './pageText'
import { openPdf } from './pdf'

const MAX_PAGES = 15
const MAX_TEXT = 8000 // повече сървърът не приема
const MIN_TEXT = 200 // под толкова не се разбира за какво е книгата

export async function firstPages(id: number): Promise<string> {
  const task = openPdf(id, myBooks.find(id))
  try {
    const pdf = await task.promise
    let text = ''
    for (let n = 1; n <= Math.min(pdf.numPages, MAX_PAGES) && text.length < MAX_TEXT; n++)
      text += `${(await extractParagraphs(await pdf.getPage(n))).join('\n')}\n`
    return text.trim().length < MIN_TEXT ? '' : text.trim().slice(0, MAX_TEXT)
  } finally {
    void task.destroy()
  }
}
