// Отваря книга с pdf.js: от изтегленото копие, ако го има, иначе от сървъра.
// В отделен файл е, за да се зарежда pdf.js (~1.7 MB) само когато трябва.
import * as pdfjs from 'pdfjs-dist'
import workerUrl from 'pdfjs-dist/build/pdf.worker.min.mjs?url'
import { contentUrl } from './api'
import type { ChunkedFile } from './bookVault'
import { myBooks, type MyBook } from './myBooks.svelte'

pdfjs.GlobalWorkerOptions.workerSrc = workerUrl

// pdf.js сам казва кои байтове му трябват - също като при сървъра (Range).
class CopySource extends pdfjs.PDFDataRangeTransport {
  onBroken = () => {}
  readonly #file: ChunkedFile

  constructor(file: ChunkedFile) {
    super(file.size, null)
    this.#file = file
  }

  requestDataRange(begin: number, end: number) {
    this.#file.read(begin, end).then(
      (bytes) => this.onDataRange(begin, bytes),
      () => this.onBroken(), // иначе pdf.js би чакал вечно
    )
  }
}

export function openPdf(id: number, copy?: MyBook): pdfjs.PDFDocumentLoadingTask {
  // Имената на шрифтовете трябват, за да се познае кое е удебелено (fontLook.ts).
  const options = { fontExtraProperties: true }
  // Файлът от сървъра идва на части - първата страница се вижда, без да се
  // чака целият.
  if (!copy) return pdfjs.getDocument({ ...options, url: contentUrl(id), withCredentials: true })
  const range = new CopySource(myBooks.file(copy))
  const task = pdfjs.getDocument({ ...options, range, disableAutoFetch: true, disableStream: true })
  range.onBroken = () => void task.destroy()
  return task
}
