<script lang="ts">
  // Четец на PDF с pdf.js (библиотеката на Firefox, Apache 2.0 лиценз).
  //
  // Мерки срещу разпространяване (плагиатство):
  //  - файлът се взима само с бисквитката за вход - връзката не работи
  //    за друг човек;
  //  - върху страницата има воден знак с имейла на студента - ако снимка
  //    на екрана "изтече", се вижда от кого е;
  //  - няма бутон "Изтегли", а десният бутон на мишката е спрян;
  //  - копираният текст е ограничен и винаги идва с източника.
  // Никоя от тях не е непробиваема (екранът винаги може да се снима) -
  // целта е да е по-трудно и да се знае откъде е изтекло.
  import { onDestroy, onMount } from 'svelte'
  import * as pdfjs from 'pdfjs-dist'
  import workerUrl from 'pdfjs-dist/build/pdf.worker.min.mjs?url'
  import { api, contentUrl } from '../lib/api'
  import { go } from '../lib/router.svelte'
  import { ReadingTracker } from '../lib/readingTracker'
  import { ai } from '../lib/ai.svelte'
  import { Notes } from '../lib/notes.svelte'
  import { extractParagraphs } from '../lib/pageText'
  import { citation, type NoteQuote } from '../lib/quotes'
  import { disposeSpeech } from '../lib/speech'
  import { buildTextLayer, paint, quoteRange, readSelection, snapToWords, steadySelection, type Picked } from '../lib/textLayer'
  import { disposeTranslator } from '../lib/translator'
  import type { Bookmark, Edition, Me } from '../lib/types'
  import AiPanel, { type Topic } from '../components/AiPanel.svelte'
  import NotesPanel from '../components/NotesPanel.svelte'
  import ReadingPanel from '../components/ReadingPanel.svelte'
  import SelectionCard from '../components/SelectionCard.svelte'

  pdfjs.GlobalWorkerOptions.workerSrc = workerUrl

  let { id, me }: { id: number; me: Me } = $props()

  let edition = $state<Edition | null>(null)
  let loadingTask: pdfjs.PDFDocumentLoadingTask | null = null
  let pdf: pdfjs.PDFDocumentProxy | null = null
  let page = $state(1)
  let pageCount = $state(0)
  let zoom = $state(1)
  let error = $state('')
  let rendering = $state(false)
  let canvas = $state<HTMLCanvasElement>()
  let viewer = $state<HTMLDivElement>()
  let tracker: ReadingTracker | null = null
  let renderTask: pdfjs.RenderTask | null = null
  let saveTimer: number | undefined
  // Отворен панел: бележки и отметки, текст (превод и слушане) или ИИ.
  let panel = $state<'none' | 'notes' | 'text' | 'ai'>('none')
  let playOnOpen = $state(false)
  let bookmarks = $state<Bookmark[]>([])
  let bookmarkError = $state('')
  // svelte-ignore state_referenced_locally (компонентът се създава наново за всяка книга)
  const notes = new Notes(id)
  let notesTab = $state<'notes' | 'marks'>('notes')
  let topic = $state<Topic>({ page: 1, passage: '', start: 0, ask: false }) // за какво се пита ИИ
  const isStudent = $derived(me.role === 'student')
  const source = $derived({ title: edition?.title ?? '', author: edition?.author ?? '', year: edition?.year ?? 0 })
  const marked = $derived(bookmarks.some((b) => Number(b.position) === page))

  const watermark = $derived(`${me.email} · ${new Date().toLocaleDateString('bg-BG')}`)

  let renderRun = 0
  async function render() {
    if (!pdf || !canvas || !viewer) return
    const run = ++renderRun
    rendering = true
    try {
      // Две рисувания върху един canvas са грешка: старото се спира и се
      // изчаква, а ако междувременно е поискано по-ново - това се отказва.
      renderTask?.cancel()
      await renderTask?.promise.catch(() => {})
      const p = await pdf.getPage(page)
      if (run !== renderRun) return
      // Страницата се вписва по ширина, после се прилага увеличението.
      const base = p.getViewport({ scale: 1 })
      const fit = Math.min((viewer.clientWidth - 16) / base.width, 2)
      const viewport = p.getViewport({ scale: fit * zoom })
      const ratio = window.devicePixelRatio || 1 // остър текст на телефон
      canvas.width = Math.floor(viewport.width * ratio)
      canvas.height = Math.floor(viewport.height * ratio)
      canvas.style.width = `${Math.floor(viewport.width)}px`
      canvas.style.height = `${Math.floor(viewport.height)}px`
      renderTask = p.render({
        canvas,
        viewport,
        transform: ratio !== 1 ? [ratio, 0, 0, ratio, 0, 0] : undefined,
      })
      await renderTask.promise
      if (run === renderRun) await placeText(p, viewport)
    } catch (e) {
      if ((e as Error).name !== 'RenderingCancelledException') error = (e as Error).message
    } finally {
      if (run === renderRun) rendering = false
    }
  }

  // --- маркиране на текст ---
  let layer = $state<HTMLDivElement>()
  let textLayer: pdfjs.TextLayer | null = null
  let layerPage = $state(0) // за коя страница е слоят с текста
  let picked = $state<Picked | null>(null)

  async function placeText(p: pdfjs.PDFPageProxy, viewport: pdfjs.PageViewport) {
    if (!layer) return
    layer.style.setProperty('--total-scale-factor', String(viewport.scale))
    if (textLayer && layerPage === p.pageNumber) {
      textLayer.update({ viewport }) // само друг размер - маркираното остава
      return
    }
    clearText()
    // Готви се настрани: при бързо прелистване не се смесват две страници.
    const fresh = layer.cloneNode(false) as HTMLDivElement
    const built = await buildTextLayer(p, viewport, fresh)
    if (page !== p.pageNumber || !layer) return
    layer.style.cssText = fresh.style.cssText
    layer.replaceChildren(...fresh.childNodes)
    textLayer = built
    layerPage = p.pageNumber
  }

  function clearText() {
    textLayer = null
    layerPage = 0
    layer?.replaceChildren()
    picked = null
  }

  // Картата се показва, когато маркирането спре да се променя.
  let settleTimer: number | undefined
  let mouseDown = false
  let downInPage = false
  function settle(delay: number) {
    clearTimeout(settleTimer)
    settleTimer = window.setTimeout(() => {
      if (mouseDown || !layer) return
      const now = readSelection(layer)
      // Същият текст - картата остава, заедно с превода в нея.
      if (now && picked?.text === now.text && picked.start === now.start) return
      if (now) picked = now
      else if (downInPage) picked = null // натиснато е другаде по страницата
    }, delay)
  }
  const onSelectionChange = () => settle(300)
  function onPointerDown(e: PointerEvent) {
    mouseDown = e.pointerType === 'mouse'
    downInPage = !!viewer?.contains(e.target as Node)
  }
  function onPointerUp(e: PointerEvent) {
    mouseDown = false
    if (layer && downInPage && e.pointerType === 'mouse') snapToWords(layer)
    settle(20)
  }
  $effect(() => (layer ? steadySelection(layer) : undefined))

  function closeCard() {
    picked = null
    document.getSelection()?.removeAllRanges()
  }

  function quotePicked() {
    if (!picked) return
    void notes.addQuote({ position: String(page), start: picked.start, text: picked.text })
    notesTab = 'notes'
    panel = 'notes'
    closeCard()
  }

  function explainPicked() {
    if (!picked) return
    topic = { page, passage: picked.text, start: picked.start, ask: true }
    panel = 'ai'
    closeCard()
  }

  async function saveAnswer(answer: string, about: Topic) {
    const quotes = about.passage && about.passage.length <= 2000
      ? [{ number: 1, position: String(about.page), start: about.start, text: about.passage }]
      : []
    const title = quotes.length ? 'Обяснение от ИИ [1]:' : `Обяснение от ИИ за стр. ${about.page}:`
    await notes.add(`${title}\n${answer}`, quotes)
  }

  // Копиране: до 1000 знака и винаги с източника - готово за цитиране.
  function onCopy(e: ClipboardEvent) {
    const text = layer && readSelection(layer)?.text
    if (!text) return
    e.preventDefault()
    const part = text.length > 1000 ? `${text.slice(0, 1000)}…` : text
    e.clipboardData?.setData('text/plain', `„${part}“ (${citation(source, page)})`)
  }

  // --- цитатите върху страницата ---
  let focused = $state<NoteQuote | null>(null)
  let focusTimer: number | undefined
  function showQuote(quote: NoteQuote) {
    focused = quote
    if (Number(quote.position) !== page) goTo(Number(quote.position))
    clearTimeout(focusTimer)
    focusTimer = window.setTimeout(() => (focused = null), 5000)
  }
  $effect(() => {
    if (!layer || !layerPage) return
    const box = layer
    const ranges = notes.quotesOn(layerPage).map((q) => quoteRange(box, q.text, q.start))
    paint('quote', ranges.filter((r) => r !== null))
    const now = focused && Number(focused.position) === layerPage ? quoteRange(box, focused.text, focused.start) : null
    paint('quote-now', now ? [now] : [])
    if (now && viewer) {
      const at = now.getBoundingClientRect()
      const view = viewer.getBoundingClientRect()
      if (at.top < view.top || at.bottom > view.bottom)
        viewer.scrollBy({ top: at.top - view.top - view.height / 4, behavior: 'smooth' })
    }
  })

  function goTo(n: number) {
    if (!pdf || n < 1 || n > pageCount) return
    if (n !== page) clearText()
    page = n
    viewer?.scrollTo({ top: 0 })
    render()
    // Докъде е стигнал - запазва се на сървъра (с малко закъснение).
    clearTimeout(saveTimer)
    saveTimer = window.setTimeout(() => api.put(`/editions/${id}/progress`, { position: String(page) }).catch(() => {}), 1000)
  }

  // Текстът на страница (за превода и гласа); веднъж извлечен, се помни.
  const texts = new Map<number, Promise<string[]>>()
  function getText(n: number): Promise<string[]> {
    let text = texts.get(n)
    if (!text) {
      text = pdf ? pdf.getPage(n).then(extractParagraphs) : Promise.resolve([])
      texts.set(n, text)
    }
    return text
  }

  function openPanel(which: 'notes' | 'text' | 'ai', play = false) {
    playOnOpen = play
    if (which === 'ai' && panel !== 'ai') topic = { page, passage: '', start: 0, ask: false }
    panel = panel === which && !play ? 'none' : which
  }

  // Мястото за страницата се променя при отворен панел, завъртян телефон
  // или преоразмерен прозорец - тогава тя се вписва наново.
  $effect(() => {
    if (!viewer) return
    let width = 0
    const observer = new ResizeObserver(([entry]) => {
      if (Math.abs(entry.contentRect.width - width) < 1) return // само височината
      width = entry.contentRect.width
      void render()
    })
    observer.observe(viewer)
    return () => observer.disconnect()
  })

  // --- отметки ---
  async function changeBookmarks(action: Promise<unknown>) {
    bookmarkError = ''
    try {
      await action
      bookmarks = await api.get<Bookmark[]>(`/editions/${id}/bookmarks`)
    } catch (e) {
      bookmarkError = (e as Error).message
    }
  }
  const saveBookmark = (position: string, note: string) =>
    changeBookmarks(api.put(`/editions/${id}/bookmarks`, { position, note }))
  const removeBookmark = (position: string) =>
    changeBookmarks(api.del(`/editions/${id}/bookmarks`, { position }))

  function onKey(e: KeyboardEvent) {
    // Стрелките в поле за писане местят курсора, а не страницата.
    if ((e.target as Element).closest?.('input, select, textarea')) return
    if (e.shiftKey || e.ctrlKey || e.altKey || e.metaKey) return // Shift + стрелка разширява маркирането
    if (e.key === 'Escape') closeCard()
    if (e.key === 'ArrowRight' || e.key === 'PageDown') goTo(page + 1)
    if (e.key === 'ArrowLeft' || e.key === 'PageUp') goTo(page - 1)
  }

  onMount(async () => {
    window.addEventListener('keydown', onKey)
    document.addEventListener('selectionchange', onSelectionChange)
    document.addEventListener('pointerdown', onPointerDown, true)
    document.addEventListener('pointerup', onPointerUp, true)
    document.addEventListener('visibilitychange', saveNotes)
    if (isStudent) void notes.load()
    try {
      edition = await api.get<Edition>(`/editions/${id}`)
      // pdf.js зарежда файла на части (Range заявки) - първата страница се
      // вижда, без да се чака целият файл.
      loadingTask = pdfjs.getDocument({ url: contentUrl(id), withCredentials: true })
      pdf = await loadingTask.promise
      pageCount = pdf.numPages
      const saved = Number(edition.progress)
      page = saved >= 1 && saved <= pageCount ? saved : 1
      await render()
      void changeBookmarks(Promise.resolve())
      tracker = new ReadingTracker(id)
      if (ai.justConnected) {
        ai.justConnected = false
        openPanel('ai')
      }
    } catch (e) {
      error = (e as Error).message
    }
  })
  const saveNotes = () => void notes.save()

  onDestroy(() => {
    tracker?.stop()
    clearTimeout(saveTimer)
    clearTimeout(settleTimer)
    clearTimeout(focusTimer)
    window.removeEventListener('keydown', onKey)
    document.removeEventListener('selectionchange', onSelectionChange)
    document.removeEventListener('pointerdown', onPointerDown, true)
    document.removeEventListener('pointerup', onPointerUp, true)
    document.removeEventListener('visibilitychange', saveNotes)
    saveNotes()
    paint('quote', [])
    paint('quote-now', [])
    disposeTranslator() // ~150 MB и още толкова за гласа
    disposeSpeech()
    renderTask?.cancel()
    void loadingTask?.destroy() // спира мрежовите заявки и worker-а на pdf.js
  })
</script>

<div class="reader">
  <header class="reader-bar">
    <button class="icon" aria-label="Назад" onclick={() => go(`/book/${id}`)}>←</button>
    <span class="reader-title">{edition?.title ?? ''}</span>
    <button class="icon" aria-label="Намали" onclick={() => { zoom = Math.max(0.5, zoom - 0.25); render() }}>−</button>
    <button class="icon" aria-label="Увеличи" onclick={() => { zoom = Math.min(3, zoom + 0.25); render() }}>+</button>
  </header>
  <div class="reader-tools" role="toolbar" aria-label="Инструменти">
    {#if isStudent}
      <button aria-pressed={marked} disabled={!pageCount} onclick={() => (marked ? removeBookmark(String(page)) : saveBookmark(String(page), ''))}>
        <span aria-hidden="true">🔖</span> {marked ? 'Отбелязана' : 'Отбележи'}
      </button>
    {/if}
    {#if isStudent}
      <button aria-pressed={panel === 'notes'} onclick={() => openPanel('notes')}><span aria-hidden="true">📝</span> Бележки{notes.list.length ? ` (${notes.list.length})` : ''}</button>
    {/if}
    <button aria-pressed={panel === 'text'} disabled={!pageCount} onclick={() => openPanel('text')}><span aria-hidden="true">🌐</span> Превод</button>
    {#if panel !== 'text'}
      <button disabled={!pageCount} onclick={() => openPanel('text', true)}><span aria-hidden="true">🎧</span> Слушай</button>
    {/if}
    <button aria-pressed={panel === 'ai'} disabled={!pageCount} onclick={() => openPanel('ai')}><span aria-hidden="true">✨</span> Обясни</button>
  </div>
  {#if bookmarkError}<p class="error reader-tools" role="alert">{bookmarkError}</p>{/if}

  <div class="reader-body">
  <!-- svelte-ignore a11y_no_static_element_interactions -->
  <!-- На телефон "десният бутон" е задържане с пръст - с него се маркира. -->
  <div class="reader-page" bind:this={viewer} oncopy={onCopy} onscroll={() => (picked = null)}
    oncontextmenu={(e) => { if (!(e instanceof PointerEvent && e.pointerType === 'touch')) e.preventDefault() }}>
    {#if error}
      <p class="error" role="alert">{error}</p>
    {:else}
      <div class="page-wrap">
        <canvas bind:this={canvas}></canvas>
        <div class="textLayer" bind:this={layer}></div>
        <div class="watermark" aria-hidden="true">
          {#each Array(6) as _}<span>{watermark}</span>{/each}
        </div>
      </div>
    {/if}
  </div>

  {#if panel === 'notes'}
    <NotesPanel {notes} {source} {bookmarks} {page} bind:tab={notesTab} onShowQuote={showQuote} onGoTo={goTo} onNote={saveBookmark} onRemove={removeBookmark} onClose={() => (panel = 'none')} />
  {:else if panel === 'ai'}
    <AiPanel edition={id} {topic} {getText} onSave={isStudent ? saveAnswer : null} onClose={() => (panel = 'none')} />
  {:else if panel === 'text'}
    <ReadingPanel {page} {pageCount} {getText} {playOnOpen} onGoTo={goTo} onListening={() => tracker?.touch()} onClose={() => (panel = 'none')} />
  {/if}
  </div>

  {#if picked}
    <SelectionCard {picked} canQuote={isStudent} onQuote={quotePicked} onExplain={explainPicked} onClose={closeCard} />
  {/if}

  <footer class="reader-bar">
    <button onclick={() => goTo(page - 1)} disabled={page <= 1}>‹ Предишна</button>
    <!-- Номерът може да се напише - иначе до стр. 150 биха трябвали 149 натискания. -->
    <label class="page-number">
      <input type="number" inputmode="numeric" min="1" max={pageCount || 1} value={page} disabled={!pageCount} aria-label="Номер на страница"
        onchange={(e) => { goTo(Math.trunc(Number(e.currentTarget.value))); e.currentTarget.value = String(page) }} />
      / {pageCount || '…'}{rendering ? ' ⏳' : ''}
    </label>
    <button onclick={() => goTo(page + 1)} disabled={page >= pageCount}>Следваща ›</button>
  </footer>
</div>
