// Как се чете на това устройство: самата страница или само текстът ѝ, с избран
// размер на шрифта. Помни се тук, а не в профила - телефонът и компютърът на
// един и същ човек имат различни екрани.
const KEY = 'library-reading'
const SIZES = [0.8, 0.9, 1, 1.15, 1.3, 1.5, 1.75, 2, 2.4, 3] // пъти спрямо обичайния

function saved(): { asText: boolean; size: number; known: boolean } {
  try {
    const { asText, size, known } = JSON.parse(localStorage.getItem(KEY) ?? '{}')
    return { asText: asText === true, size: SIZES.includes(size) ? size : 1, known: known === true }
  } catch {
    return { asText: false, size: 1, known: false }
  }
}

class Reading {
  asText = $state(false)
  size = $state(1)
  known = $state(false) // вече е ползвал "Аа" - не му трябва подсказка
  smallest = $derived(this.size === SIZES[0])
  largest = $derived(this.size === SIZES[SIZES.length - 1])

  constructor() {
    Object.assign(this, saved())
  }

  toggle() {
    this.asText = !this.asText
    this.known = true
    this.#save()
  }

  resize(steps: 1 | -1) {
    this.size = SIZES[SIZES.indexOf(this.size) + steps] ?? this.size
    this.#save()
  }

  #save() {
    localStorage.setItem(KEY, JSON.stringify({ asText: this.asText, size: this.size, known: this.known }))
  }
}

export const reading = new Reading()
