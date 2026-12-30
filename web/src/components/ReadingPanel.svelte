<script lang="ts">
  // Текстът на страницата: превод на български и слушане с ИИ глас.
  //
  // Преводът и гласът се смятат на устройството на студента (вж.
  // lib/translator.ts и lib/speech.ts). Двете работят и заедно: английска
  // книга може да се СЛУША на български.
  import { onDestroy, onMount, untrack } from 'svelte'
  import { downloadStatus } from '../lib/aiFiles'
  import { isCyrillic, speakable, splitSentences } from '../lib/pageText'
  import { claimAudio, pauseAudio, playBlob, setSpeed } from '../lib/player'
  import { loadVoice, synthesize, type VoiceLang } from '../lib/speech'
  import { loadTranslator, translate } from '../lib/translator'
  import LetterSize from './LetterSize.svelte'

  let {
    page,
    pageCount,
    getText,
    playOnOpen,
    onResize,
    onGoTo,
    onListening,
    onClose,
  }: {
    page: number
    pageCount: number
    getText: (page: number) => Promise<string[]> // абзаците на страницата
    playOnOpen: boolean
    onResize: (steps: 1 | -1) => void
    onGoTo: (page: number) => void
    onListening: () => void // вика се, докато гласът говори
    onClose: () => void
  } = $props()

  let lang = $state<VoiceLang>('bg')
  let showOriginal = $state(false)
  let bulgarianBook = $state(false) // текстът е на кирилица - няма какво да се превежда
  let original = $state<string[]>([])
  let shown = $state<string[]>([]) // абзаците на избрания език (преводът идва един по един)
  let loading = $state(false)
  let status = $state('')
  let error = $state('')

  // --- текст и превод ------------------------------------------------------
  const translations = new Map<string, Promise<string>>() // английски абзац -> превод
  let textRun = 0 // отговор за вече сменена страница се пренебрегва

  const progress = (what: string, run: number) => downloadStatus(what, (s) => { if (run === textRun) status = s })

  function translated(paragraph: string): Promise<string> {
    let result = translations.get(paragraph)
    if (!result) {
      result = translate(paragraph)
      result.catch(() => translations.delete(paragraph))
      translations.set(paragraph, result)
    }
    return result
  }

  async function loadText() {
    const run = ++textRun
    loading = true
    error = status = ''
    original = []
    shown = []
    try {
      const paragraphs = await getText(page)
      if (run !== textRun) return
      original = paragraphs
      if (paragraphs.length) bulgarianBook = isCyrillic(paragraphs)
      if (bulgarianBook || lang === 'en') {
        shown = paragraphs
        return
      }
      status = 'Зареждане на преводача…'
      await loadTranslator(progress('Сваляне на преводача', run))
      if (run !== textRun) return
      status = ''
      for (const paragraph of paragraphs) {
        const text = await translated(paragraph)
        if (run !== textRun) return
        shown = [...shown, text]
      }
    } catch (e) {
      if (run === textRun) error = (e as Error).message
    } finally {
      if (run === textRun) {
        loading = false
        status = ''
      }
    }
  }

  // Преводът на следващата страница се подготвя предварително, за да няма
  // пауза, когато гласът стигне до нея.
  async function prepareNextPage() {
    if (page >= pageCount || lang !== 'bg' || bulgarianBook) return
    for (const paragraph of await getText(page + 1)) await translated(paragraph).catch(() => {})
  }

  // --- слушане ---------------------------------------------------------------
  const voiceLang = $derived<VoiceLang>(bulgarianBook ? 'bg' : lang)
  const paragraphs = $derived(shown.map((p) => splitSentences(p, voiceLang)))
  const sentences = $derived(paragraphs.flat())
  // Номерът на първото изречение във всеки абзац.
  const offsets = $derived.by(() => {
    let n = 0
    return paragraphs.map((p) => (n += p.length) - p.length)
  })

  let playing = $state(false)
  let current = $state(-1)
  let speed = $state(1)
  let playRun = 0
  let sounds = new Map<string, Promise<Blob>>() // изречение -> готов звук
  let body = $state<HTMLDivElement>()

  function sound(sentence: string): Promise<Blob> {
    let result = sounds.get(sentence)
    if (!result) {
      result = synthesize(voiceLang, sentence)
      result.catch(() => {})
      sounds.set(sentence, result)
    }
    return result
  }

  const wait = (ms: number) => new Promise((resolve) => setTimeout(resolve, ms))

  async function play(from: number) {
    const run = ++playRun
    playing = true
    error = ''
    claimAudio(stop)
    try {
      status = 'Зареждане на гласа…'
      await loadVoice(voiceLang, progress('Сваляне на гласа', textRun))
      if (run !== playRun) return
      status = ''
      for (let i = from; ; i++) {
        while (i >= sentences.length && loading) {
          await wait(100) // преводът още идва
          if (run !== playRun) return
        }
        if (error) return stop()
        if (i >= sentences.length) break
        const text = speakable(sentences[i])
        if (!/[\p{L}\p{N}]/u.test(text)) continue
        current = i
        body?.querySelector(`[data-sentence="${i}"]`)?.scrollIntoView({ block: 'nearest', behavior: 'smooth' })
        const blob = await sound(text)
        if (run !== playRun) return
        // Следващото изречение се смята, докато се слуша това.
        if (i + 1 < sentences.length) void sound(speakable(sentences[i + 1])).catch(() => {})
        else if (!loading) void prepareNextPage().catch(() => {})
        await playBlob(blob)
        sounds.delete(text)
        if (run !== playRun) return
        onListening()
      }
      if (page < pageCount) onGoTo(page + 1) // $effect по-долу продължава с новата страница
      else stop()
    } catch (e) {
      if (run !== playRun) return
      stop()
      error = (e as Error).message
    }
  }

  function stop() {
    playRun++
    playing = false
    status = ''
    pauseAudio(stop)
  }

  function toggle() {
    if (playing) stop()
    else void play(Math.max(0, current))
  }

  function changeLang(value: string) {
    lang = value as VoiceLang
    restart()
  }

  // Нова страница или език: новият текст, а ако се е слушало - продължава.
  function restart() {
    const wasPlaying = playing
    stop()
    current = -1
    sounds = new Map()
    void loadText()
    if (wasPlaying) void play(0)
  }

  $effect(() => {
    void page
    untrack(restart)
  })
  $effect(() => {
    setSpeed(speed)
  })

  onMount(() => {
    if (playOnOpen) void play(0)
  })
  onDestroy(() => {
    stop()
    textRun++
  })
</script>

<aside class="side" aria-label="Текст, превод и слушане">
  <div class="side-head">
    <LetterSize {onResize} />
    <span class="grow"></span>
    {#if !bulgarianBook}
      <select value={lang} onchange={(e) => changeLang(e.currentTarget.value)} aria-label="Език на текста">
        <option value="bg">Превод на български</option>
        <option value="en">Оригинал (английски)</option>
      </select>
    {/if}
    <button class="icon" aria-label="Затвори" onclick={onClose}>✕</button>
  </div>

  <div class="player">
    <button class="primary" onclick={toggle}>{playing ? '⏸ Пауза' : '▶ Слушай'}</button>
    <button class="icon" aria-label="Предишно изречение" disabled={!playing || current <= 0} onclick={() => play(current - 1)}>⏮</button>
    <button class="icon" aria-label="Следващо изречение" disabled={!playing || current + 1 >= sentences.length} onclick={() => play(current + 1)}>⏭</button>
    <span class="grow"></span>
    <select bind:value={speed} aria-label="Скорост на гласа">
      {#each [0.75, 1, 1.25, 1.5, 2] as s (s)}<option value={s}>{s.toLocaleString('bg-BG')}×</option>{/each}
    </select>
  </div>

  <div class="side-body" bind:this={body} oncontextmenu={(e) => e.preventDefault()} role="presentation">
    {#if error}<p class="error" role="alert">{error}</p>{/if}
    {#if status}<p class="muted" role="status">{status}</p>{/if}
    {#if !loading && !error && original.length === 0}
      <p class="muted">На тази страница няма текст (само изображение).</p>
    {/if}

    <div class="reading-text" lang={voiceLang}>
      {#each paragraphs as parts, p (p)}
        <p>
          {#each parts as sentence, s (s)}
            {@const n = offsets[p] + s}
            <!-- svelte-ignore a11y_click_events_have_key_events, a11y_no_static_element_interactions -->
            <span class="sentence" class:now={playing && n === current} data-sentence={n} onclick={() => play(n)}>{sentence}</span>{' '}
          {/each}
        </p>
        {#if showOriginal && lang === 'bg' && !bulgarianBook}<p class="original" lang="en">{original[p]}</p>{/if}
      {/each}
    </div>
    {#if loading && !status}<p class="muted">Превеждане…</p>{/if}

    {#if lang === 'bg' && !bulgarianBook && shown.length}
      <label class="check small">
        <input type="checkbox" bind:checked={showOriginal} /> Покажи и английския текст
      </label>
      <p class="muted small">Машинен превод – за изпит и цитиране проверявайте в оригинала.</p>
    {/if}
  </div>
</aside>
