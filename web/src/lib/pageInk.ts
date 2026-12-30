// Какво е нарисувано на страницата освен текста: схеми, снимки, таблици.
//
// PDF не казва "тук има фигура" - само рисува линии, букви и снимки една след
// друга. Затова се гледа готовата картинка на страницата: буквите, които вече
// са прочетени като текст, се заличават, а каквото остане, е фигура.
// Един пиксел е една точка от PDF (1/72 инч) - за мястото това стига.

export interface Box {
  x0: number
  y0: number // от горния край на страницата надолу
  x1: number
  y1: number
}

// Петно: нарисувани неща, които се допират.
export interface Spot extends Box {
  cells: Set<number>
}

const CELL = 4 // страницата се дели на клетки 4x4 точки
const CONTRAST = 48 // колко да се различава цветът от фона (от 255)

export class Ink {
  readonly #width: number
  readonly #height: number
  readonly #columns: number
  readonly #on: Uint8Array // 1 = нарисувано

  constructor(rgba: ArrayLike<number>, width: number, height: number) {
    this.#width = width
    this.#height = height
    this.#columns = Math.ceil(width / CELL)
    this.#on = new Uint8Array(width * height)
    // Фонът е най-честият цвят: бяло, а при снимана книга - хартията.
    const colors = new Uint32Array(4096)
    for (let i = 0; i < rgba.length; i += 4) colors[((rgba[i] >> 4) << 8) | ((rgba[i + 1] >> 4) << 4) | (rgba[i + 2] >> 4)]++
    const paper = colors.indexOf(colors.reduce((a, b) => Math.max(a, b)))
    const [r, g, b] = [paper >> 8, (paper >> 4) & 15, paper & 15].map((c) => c * 16 + 8)
    for (let i = 0, k = 0; i < this.#on.length; i++, k += 4)
      if (Math.max(Math.abs(rgba[k] - r), Math.abs(rgba[k + 1] - g), Math.abs(rgba[k + 2] - b)) > CONTRAST) this.#on[i] = 1
  }

  erase(box: Box) {
    this.#paint(box, 0)
  }

  fill(box: Box) {
    this.#paint(box, 1)
  }

  #paint(box: Box, value: 0 | 1) {
    const x0 = Math.max(0, Math.floor(box.x0))
    const x1 = Math.min(this.#width, Math.ceil(box.x1))
    for (let y = Math.max(0, Math.floor(box.y0)); y < Math.min(this.#height, Math.ceil(box.y1)); y++)
      if (x1 > x0) this.#on.fill(value, y * this.#width + x0, y * this.#width + x1)
  }

  // Дългите прави линии: хоризонталните (над и под таблица) или отвесните
  // (страни на рамка). Търсят се преди erase(): заличеният текст отнася и
  // част от линията до него.
  rules(length: number, upright = false): Box[] {
    const [across, along] = upright ? [this.#width, this.#height] : [this.#height, this.#width]
    const on = (i: number, k: number) => this.#on[upright ? k * this.#width + i : i * this.#width + k]
    const found: { from: number; to: number; first: number; last: number }[] = []
    for (let i = 0; i < across; i++)
      for (let k = 0; k < along; k++) {
        if (!on(i, k)) continue
        const from = k
        // Линията може да е нарисувана на две части - малка дупка не я къса.
        while (k < along && (on(i, k) || on(i, k + 1) || on(i, k + 2))) k++
        if (k - from < length) continue
        const same = found.find((r) => r.last === i - 1 && Math.abs(r.from - from) < 3 && Math.abs(r.to - k) < 3)
        if (same) same.last = i
        else found.push({ from, to: k, first: i, last: i })
      }
    return found
      .filter((r) => r.last - r.first < 4) // по-дебелото е фон или снимка
      .map((r) => (upright ? { x0: r.first, x1: r.last + 1, y0: r.from, y1: r.to } : { x0: r.from, x1: r.to, y0: r.first, y1: r.last + 1 }))
  }

  spots(): Spot[] {
    const rows = Math.ceil(this.#height / CELL)
    const count = new Uint8Array(this.#columns * rows)
    for (let y = 0; y < this.#height; y++)
      for (let x = 0; x < this.#width; x++)
        if (this.#on[y * this.#width + x]) count[Math.floor(y / CELL) * this.#columns + Math.floor(x / CELL)]++

    const spots: Spot[] = []
    const seen = new Uint8Array(count.length)
    for (let start = 0; start < count.length; start++) {
      if (seen[start] || count[start] < 2) continue
      // Обхожда всички допиращи се клетки, като тръгва от тази.
      const cells = [start]
      seen[start] = 1
      const spot: Spot = { x0: Infinity, y0: Infinity, x1: 0, y1: 0, cells: new Set() }
      for (let cell = cells.pop(); cell !== undefined; cell = cells.pop()) {
        const x = cell % this.#columns
        const y = Math.floor(cell / this.#columns)
        spot.cells.add(cell)
        spot.x0 = Math.min(spot.x0, x * CELL)
        spot.y0 = Math.min(spot.y0, y * CELL)
        spot.x1 = Math.max(spot.x1, (x + 1) * CELL)
        spot.y1 = Math.max(spot.y1, (y + 1) * CELL)
        for (let ny = Math.max(0, y - 1); ny <= Math.min(rows - 1, y + 1); ny++)
          for (let nx = Math.max(0, x - 1); nx <= Math.min(this.#columns - 1, x + 1); nx++) {
            const next = ny * this.#columns + nx
            if (seen[next] || count[next] < 2) continue
            seen[next] = 1
            cells.push(next)
          }
      }
      spots.push(spot)
    }
    return spots
  }

  // Каква част от правоъгълника заема петното (0..1).
  share(spot: Spot, box: Box): number {
    let on = 0
    let all = 0
    for (let y = Math.floor(box.y0 / CELL); y < box.y1 / CELL; y++)
      for (let x = Math.floor(box.x0 / CELL); x < box.x1 / CELL; x++) {
        all++
        if (spot.cells.has(y * this.#columns + x)) on++
      }
    return all ? on / all : 0
  }
}

// Къде са снимките на страницата. pdf.js помни по три ъгъла на всяка (x, y),
// като част от ширината и височината: горен ляв, долен ляв, горен десен.
export function photoBoxes(corners: ArrayLike<number>, width: number, height: number): Box[] {
  const photos: Box[] = []
  for (let i = 0; i + 5 < corners.length; i += 6) {
    const xs = [corners[i], corners[i + 2], corners[i + 4], corners[i + 2] + corners[i + 4] - corners[i]]
    const ys = [corners[i + 1], corners[i + 3], corners[i + 5], corners[i + 3] + corners[i + 5] - corners[i + 1]]
    photos.push({ x0: Math.min(...xs) * width, x1: Math.max(...xs) * width, y0: Math.min(...ys) * height, y1: Math.max(...ys) * height })
  }
  return photos
}

export const union = (a: Box, b: Box): Box => ({
  x0: Math.min(a.x0, b.x0),
  y0: Math.min(a.y0, b.y0),
  x1: Math.max(a.x1, b.x1),
  y1: Math.max(a.y1, b.y1),
})

// Дали между двата правоъгълника има най-много distance празно място.
export const near = (a: Box, b: Box, distance: number): boolean =>
  a.x0 - b.x1 <= distance && b.x0 - a.x1 <= distance && a.y0 - b.y1 <= distance && b.y0 - a.y1 <= distance

// Дали средата на малкия правоъгълник е в големия.
export function holds(big: Box, small: Box): boolean {
  const x = (small.x0 + small.x1) / 2
  const y = (small.y0 + small.y1) / 2
  return x > big.x0 && x < big.x1 && y > big.y0 && y < big.y1
}
