// Обяснения от ИИ през OpenRouter, с акаунта на студента
// (вж. server/src/aiassistant.h).
//
// Ключът не минава оттук: сървърът го държи в HttpOnly бисквитка, до която
// JavaScript няма достъп. Тук се знае само дали студентът е влязъл и колко
// въпроса му остават днес.
import type { AiQuota } from './aiText'
import { api, ApiError } from './api'

interface AiStatus {
  connected: boolean
  loginUrl: string // страницата за вход на OpenRouter
}

export type AiTask = 'explain' | 'simpler' | 'example' | 'summary' | 'question'
export interface AiTurn {
  role: 'assistant' | 'user'
  text: string
  model?: string // кой модел е отговорил
}

const LOGIN_KEY = 'library-ai-login'
const LOGIN_MINUTES = 10 // толкова важи и кодът на OpenRouter

const base64url = (bytes: Uint8Array) =>
  btoa(String.fromCharCode(...bytes)).replaceAll('+', '-').replaceAll('/', '_').replaceAll('=', '')
const randomText = () => base64url(crypto.getRandomValues(new Uint8Array(32)))

class Ai {
  status = $state<AiStatus | null>(null)
  quota = $state<AiQuota | null>(null) // null = OpenRouter не казва число
  error = $state('')
  justConnected = $state(false) // току-що се е върнал от входа (в книга)

  #loading: Promise<void> | null = null

  #apply(status: AiStatus) {
    this.status = status
    this.error = ''
    this.quota = null
    void this.loadQuota()
  }

  load(): Promise<void> {
    this.#loading ??= api
      .get<AiStatus>('/ai')
      .then(
        (status) => this.#apply(status),
        (e: Error) => void (this.error = e.message),
      )
      .finally(() => (this.#loading = null))
    return this.#loading
  }

  // Брои OpenRouter, не ние - затова се пита след всеки отговор.
  async loadQuota() {
    if (!this.status?.connected) return
    try {
      const { limit, remaining } = await api.get<Partial<AiQuota>>('/ai/quota')
      this.quota = limit && remaining !== undefined ? { limit, remaining } : null
    } catch (e) {
      if (e instanceof ApiError && e.code === 'ai_key') this.expired(e.message)
      else this.quota = null // без число, но въпросът пак може да мине
    }
  }

  // OpenRouter вече не приема ключа. Сървърът е изтрил бисквитката, а тук
  // отново се показва бутонът за вход.
  expired(message: string) {
    if (this.status) this.status.connected = false
    this.quota = null
    this.error = message
  }

  async disconnect() {
    this.#apply(await api.del<AiStatus>('/ai'))
  }

  // --- вход (OAuth с PKCE) ---
  // 1) Измисляме тайна (verifier) и пращаме само отпечатъка ѝ (challenge).
  // 2) Студентът влиза в OpenRouter (с Google) и разрешава достъпа.
  // 3) Връща се с еднократен код; кодът + тайната се сменят за ключ. Който
  //    е видял само адреса с кода, няма тайната и не може да вземе ключа.
  async startLogin(returnTo = location.hash) {
    const verifier = randomText()
    const state = randomText()
    const digest = await crypto.subtle.digest('SHA-256', new TextEncoder().encode(verifier))
    localStorage.setItem(LOGIN_KEY, JSON.stringify({ verifier, state, hash: returnTo, time: Date.now() }))
    const url = new URL(this.status!.loginUrl)
    url.search = new URLSearchParams({
      callback_url: `${location.origin}/`,
      code_challenge: base64url(new Uint8Array(digest)),
      code_challenge_method: 'S256',
      state,
      key_label: 'Библиотека ТрУ',
      // Питаме само безплатни модели, така че ключът не харчи нищо. Таванът
      // и срокът са предпазител, ако някой ден бъде откраднат.
      limit: '1.00',
      expiration: '90-days',
    }).toString()
    location.assign(url)
  }

  // При отваряне на приложението: връщаме ли се от входа?
  async finishLogin() {
    const params = new URLSearchParams(location.search)
    const code = params.get('code')
    if (!code && !params.has('error')) return
    const saved = JSON.parse(localStorage.getItem(LOGIN_KEY) ?? 'null')
    localStorage.removeItem(LOGIN_KEY)
    // Кодът се маха от адреса, а студентът се връща, където е чел.
    history.replaceState(null, '', `/${saved?.hash ?? ''}`)
    window.dispatchEvent(new HashChangeEvent('hashchange'))
    let error = ''
    if (!code) {
      error = 'Входът в OpenRouter е отказан.' // при отказ OpenRouter не връща и state
    } else if (!saved || saved.state !== params.get('state') || Date.now() - saved.time > LOGIN_MINUTES * 60_000) {
      error = 'Входът в OpenRouter изтече или не е започнат оттук. Опитайте отново.'
    } else {
      try {
        this.#apply(await api.post<AiStatus>('/ai/connect', { code, verifier: saved.verifier }))
      } catch (e) {
        error = (e as Error).message
      }
    }
    if (error) {
      await this.load() // преди съобщението, защото зареждането изчиства старите грешки
      this.error = error
    }
    // Четецът отваря панела - там се вижда и грешката. От "Профил" не: там
    // тя е пред очите му, а панелът би изскочил в следващата книга.
    this.justConnected = location.hash.startsWith('#/read/')
  }

  forget() {
    this.status = null
    this.quota = null
    this.error = ''
  }
}

export const ai = new Ai()

export interface AiRequest {
  task: AiTask
  question?: string
  passage: string
  pageText: string
  page: number
  turns: AiTurn[]
}

// Пита и вика onText за всяко парче от отговора. Сървърът праща по един
// JSON на ред. Връща кой модел е отговорил.
export async function askAi(
  edition: number,
  request: AiRequest,
  onText: (text: string) => void,
  signal: AbortSignal,
): Promise<string> {
  const response = await fetch(`/api/v1/editions/${edition}/explain`, {
    method: 'POST',
    credentials: 'same-origin',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(request),
    signal,
  })
  if (!response.ok || !response.body) {
    const data = await response.json().catch(() => ({}))
    throw new ApiError(response.status, data.error ?? `Грешка ${response.status}`, data.code ?? '')
  }
  const reader = response.body.pipeThrough(new TextDecoderStream()).getReader()
  let rest = ''
  for (;;) {
    const { done, value } = await reader.read()
    if (done) throw new Error('Връзката прекъсна, преди отговорът да завърши.')
    const lines = (rest + value).split('\n')
    rest = lines.pop() ?? ''
    for (const line of lines) {
      if (!line) continue
      const message = JSON.parse(line) as { text?: string; done?: boolean; model?: string; error?: string }
      if (message.error) throw new Error(message.error)
      if (message.text) onText(message.text)
      if (message.done) return message.model ?? ''
    }
  }
}
