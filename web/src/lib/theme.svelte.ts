// Светла или тъмна тема. Цветовете са в app.css (:root[data-theme='dark']);
// тук се решава само коя от двете важи. Първия път я слага public/theme.js.
export type ThemeChoice = 'auto' | 'light' | 'dark' // auto = като устройството

const KEY = 'library-theme'
const system = matchMedia('(prefers-color-scheme: dark)')

function savedChoice(): ThemeChoice {
  const saved = localStorage.getItem(KEY)
  return saved === 'light' || saved === 'dark' ? saved : 'auto'
}

class Theme {
  choice = $state<ThemeChoice>(savedChoice())
  #system = $state(system.matches)
  dark = $derived(this.choice === 'auto' ? this.#system : this.choice === 'dark')

  constructor() {
    // Телефонът сам минава на тъмно вечер - приложението го следва.
    system.addEventListener('change', (e) => {
      this.#system = e.matches
      this.#apply()
    })
    this.#apply()
  }

  set(choice: ThemeChoice) {
    this.choice = choice
    if (choice === 'auto') localStorage.removeItem(KEY)
    else localStorage.setItem(KEY, choice)
    this.#apply()
  }

  toggle() {
    this.set(this.dark ? 'light' : 'dark')
  }

  #apply() {
    document.documentElement.dataset.theme = this.dark ? 'dark' : 'light'
    // Цветът на лентата на телефона над приложението.
    document.querySelector('meta[name="theme-color"]')?.setAttribute('content', this.dark ? '#1c1f24' : '#1f5d99')
  }
}

export const theme = new Theme()
