// Сваляне на моделите за превод и глас (от нашия сървър, папка /ai).
// Свалят се веднъж: остават в кеша на браузъра и после зареждат веднага.

// При смяна на моделите се вдига номерът - старите се изтриват.
const CACHE = 'library-ai-1'

export type Progress = (loadedBytes: number, totalBytes: number) => void

const megabytes = (n: number) => (n / 1e6).toFixed(0)
export const downloadStatus =
  (what: string, show: (status: string) => void): Progress =>
  (loaded, total) =>
    show(`${what}: ${megabytes(loaded)} от ${megabytes(total)} MB (само първия път)`)

// Сваля няколко файла наведнъж с общ брояч за напредъка.
export async function fetchModelFiles(paths: string[], onProgress: Progress): Promise<ArrayBuffer[]> {
  // caches липсва, ако страницата не е през HTTPS (или localhost).
  const cache = 'caches' in self ? await openCache() : null
  const loaded = paths.map(() => 0)
  const total = paths.map(() => 0)
  const report = () => onProgress(sum(loaded), sum(total))

  return Promise.all(
    paths.map(async (path, i) => {
      const url = `/ai/${path}`
      const saved = await cache?.match(url)
      if (saved) return saved.arrayBuffer()

      const response = await fetch(url)
      // Липсващ файл връща index.html (приложението е едностранично).
      if (!response.ok || !response.body || response.headers.get('content-type')?.includes('text/html'))
        throw new Error('Моделите за превод и глас не са качени на сървъра.')
      total[i] = Number(response.headers.get('content-length') ?? 0)
      const chunks: Uint8Array<ArrayBuffer>[] = []
      const reader = response.body.getReader()
      for (;;) {
        const { done, value } = await reader.read()
        if (done) break
        chunks.push(value)
        loaded[i] += value.length
        report()
      }
      const blob = new Blob(chunks)
      // Ако няма място на устройството, просто ще се свали пак другия път.
      await cache?.put(url, new Response(blob)).catch(() => {})
      return blob.arrayBuffer()
    }),
  )
}

async function openCache(): Promise<Cache> {
  for (const name of await caches.keys())
    if (name.startsWith('library-ai-') && name !== CACHE) await caches.delete(name)
  return caches.open(CACHE)
}

export async function gunzip(data: ArrayBuffer): Promise<ArrayBuffer> {
  const stream = new Blob([data]).stream().pipeThrough(new DecompressionStream('gzip'))
  return new Response(stream).arrayBuffer()
}

const sum = (values: number[]) => values.reduce((a, b) => a + b, 0)
