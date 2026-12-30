<script lang="ts">
  // Четец на PDF с pdf.js (библиотеката на Firefox, Apache 2.0 лиценз).
  //
  // Мерки срещу разпространяване (плагиатство):
  //  - файлът се взима само с бисквитката за вход - връзката не работи
  //    за друг човек;
  //  - върху страницата има воден знак с имейла на студента - ако снимка
  //    на екрана "изтече", се вижда от кого е;
  //  - "Изтегли" пази книгата шифрована в приложението, а не като файл
  //    (вж. lib/myBooks.svelte.ts), а десният бутон на мишката е спрян;
  //  - копираният текст е ограничен и винаги идва с източника.
  // Никоя от тях не е непробиваема (екранът винаги може да се снима) -
  // целта е да е по-трудно и да се знае откъде е изтекло.
  import { flushSync, onDestroy, onMount, tick, untrack } from 'svelte'
  import type * as pdfjs from 'pdfjs-dist'
  import { api, type ApiError } from '../lib/api'
  import { connection } from '../lib/connection.svelte'
  import { go } from '../lib/router.svelte'
  import { ReadingTracker } from '../lib/readingTracker'
  import { ai } from '../lib/ai.svelte'
  import { myBooks } from '../lib/myBooks.svelte'
  import { Notes } from '../lib/notes.svelte'
  import { extractParagraphs } from '../lib/pageText'
  import { readPage, type PageView } from '../lib/pageView'
  import { openPdf } from '../lib/pdf'
  import { citation, type NoteQuote } from '../lib/quotes'
  import { reading } from '../lib/reading.svelte'
  import { restorePlace, topBlock, type ScrollPlace } from '../lib/scrollPlace'
  import { disposeSpeech } from '../lib/speech'
  import { buildTextLayer, paint, quoteRange, readSelection, snapToWords, steadySelection, type Picked } from '../lib/textLayer'
  import { disposeTranslator } from '../lib/translator'
  import type { Bookmark, Edition, Me } from '../lib/types'
  import AiPanel, { type Topic } from '../components/AiPanel.svelte'
  import LetterSize from '../components/LetterSize.svelte'
  import NotesPanel from '../components/NotesPanel.svelte'
  import PageText from '../components/PageText.svelte'
  import ReadingPanel from '../components/ReadingPanel.svelte'
  import SelectionCard from '../components/SelectionCard.svelte'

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
  let body = $state<HTMLDivElement>() // страницата и панелът до нея
  let pageHeight = 0 // в точки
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
    if (reading.asText) return showText()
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
      pageHeight = base.height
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

  // --- страницата като текст, с избран размер на шрифта ---
  let view = $state.raw<PageView | null>(null)
  let flow = $state<HTMLElement>()
  const views = new Map<number, PageView>() // готовите: тази, съседните и малко назад
  let reader: Promise<unknown> = Promise.resolve() // подреждат се една по една

  async function showText() {
    if (!pdf || !viewer) return
    const run = ++renderRun
    renderTask?.cancel()
    rendering = view?.page !== page
    if (!rendering) return // само ширината е друга - редовете сами се пренареждат
    try {
      const ready = await getView(page, () => run === renderRun)
      if (!ready || run !== renderRun) return
      keep = null
      viewer.scrollTop = 0
      view = ready
      if (page < pageCount) void getView(page + 1, () => run === renderRun).catch(() => {}) // за да няма чакане
    } catch (e) {
      if (run === renderRun) error = (e as Error).message
    } finally {
      if (run === renderRun) rendering = false
    }
  }

  // При бързо прелистване прескочените страници не се подреждат (wanted).
  function getView(n: number, wanted: () => boolean): Promise<PageView | undefined> {
    const work = reader.then(async () => {
      const ready = views.get(n)
      if (ready || !wanted()) return ready
      const fresh = await readPage(await pdf!.getPage(n))
      views.set(n, fresh)
      for (const old of views.keys()) if (views.size > 5 && Math.abs(old - page) > 1) views.delete(old)
      return fresh
    })
    reader = work.catch(() => {})
    return work
  }

  let keep: ScrollPlace | null = null // докъде е превъртян текстът

  function resizeText(steps: 1 | -1) {
    closeCard()
    // Текстът и панелът до него се превъртат поотделно - всеки си пази мястото.
    const side = body?.querySelector('.side-body')
    const [place, sidePlace] = [topBlock(viewer, flow), topBlock(side, side?.querySelector('.reading-text') ?? side)]
    reading.resize(steps)
    flushSync()
    restorePlace(viewer, place)
    restorePlace(side, sidePlace)
    keep = place
  }

  // Увеличената страница става по-широка от екрана. Който иска само по-едри
  // букви, може да не знае за "Аа" - подсказва му се веднъж на отваряне.
  let tip = $state(false)
  let tipTimer: number | undefined
  async function zoomPage(steps: 1 | -1) {
    zoom = Math.min(3, Math.max(0.5, zoom + steps * 0.25))
    await render()
    if (reading.known || tipTimer || !viewer || !canvas || canvas.clientWidth <= viewer.clientWidth) return
    tip = true
    tipTimer = window.setTimeout(() => (tip = false), 8000)
  }

  // От страницата към текста и обратно - на същото място.
  async function switchView() {
    if (!viewer) return
    closeCard()
    tip = false
    const top = viewer.getBoundingClientRect().top
    if (reading.asText) {
      const y = Number((topBlock(viewer, flow)?.block as HTMLElement | undefined)?.dataset.y ?? 0)
      clearText()
      reading.toggle()
      await tick() // canvas-ът се появява наново
      await render()
      if (y && canvas && pdf) viewer.scrollTop += canvas.getBoundingClientRect().top - top + y * pointSize() - 8
    } else {
      const y = canvas ? (top - canvas.getBoundingClientRect().top) / pointSize() : 0
      clearText()
      reading.toggle()
      await showText()
      flushSync()
      const block = y > 0 && [...(flow?.children ?? [])].find((b) => Number((b as HTMLElement).dataset.y) >= y)
      if (block) viewer.scrollTop += block.getBoundingClientRect().top - top - 8
    }
  }
  const pointSize = () => (canvas && pageHeight ? canvas.getBoundingClientRect().height / pageHeight : 1)

  // --- маркиране на текст ---
  let layer = $state<HTMLDivElement>()
  let textLayer: pdfjs.TextLayer | null = null
  let layerPage = $state(0) // за коя страница е слоят с текста
  let picked = $state<Picked | null>(null)
  // Къде се маркира: в слоя върху страницата или в подредения наново текст.
  const surface = $derived(reading.asText ? flow : layer)
  const surfacePage = $derived(reading.asText ? (view?.page ?? 0) : layerPage)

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
      if (mouseDown || !surface) return
      const now = readSelection(surface)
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
    if (surface && downInPage && e.pointerType === 'mouse') snapToWords(surface)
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
    const text = surface && readSelection(surface)?.text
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
    if (!surface || !surfacePage) return
    const box = surface
    const ranges = notes.quotesOn(surfacePage).map((q) => quoteRange(box, q.text, q.start))
    paint('quote', ranges.filter((r) => r !== null))
    const now = focused && Number(focused.position) === surfacePage ? quoteRange(box, focused.text, focused.start) : null
    paint('quote-now', now ? [now] : [])
    if (now && viewer) {
      const at = now.getBoundingClientRect()
      const view = viewer.getBoundingClientRect()
      if (at.top < view.top || at.bottom > view.bottom)
        viewer.scrollBy({ top: at.top - view.top - view.height / 4, behavior: 'smooth' })
    }
  })

  // atEnd: назад с PageUp се влиза от края на предишната страница.
  async function goTo(n: number, atEnd = false) {
    if (!pdf || n < 1 || n > pageCount) return
    if (n !== page) clearText()
    page = n
    if (!reading.asText) viewer?.scrollTo({ top: 0 }) // текстът се мести, когато е готов
    void render().then(() => {
      if (atEnd && page === n) viewer?.scrollTo({ top: viewer.scrollHeight })
    })
    // Докъде е стигнал - записва се с малко закъснение, а не при всяко
    // прелистване.
    clearTimeout(saveTimer)
    saveTimer = window.setTimeout(savePosition, 1000)
  }

  // На сървъра, а за изтеглена книга - и на устройството (може да няма връзка).
  function savePosition() {
    clearTimeout(saveTimer)
    saveTimer = undefined
    const position = String(page)
    const saving = myBooks.find(id) ? myBooks.moved(id, position) : api.put(`/editions/${id}/progress`, { position })
    saving.catch(() => {})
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
      if (reading.asText) restorePlace(viewer, keep)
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
    if (e.key === 'ArrowRight') goTo(page + 1)
    if (e.key === 'ArrowLeft') goTo(page - 1)
    if (e.key === 'PageDown') scrollOrTurn(e, 1)
    if (e.key === 'PageUp') scrollOrTurn(e, -1)
  }
  // Първо до края на страницата и чак тогава - на следващата.
  function scrollOrTurn(e: KeyboardEvent, direction: 1 | -1) {
    if (!viewer) return
    e.preventDefault()
    const left = direction > 0 ? viewer.scrollHeight - viewer.clientHeight - viewer.scrollTop : viewer.scrollTop
    if (left > 4) viewer.scrollBy({ top: direction * viewer.clientHeight * 0.9 })
    else goTo(page + direction, direction < 0)
  }

  onMount(async () => {
    window.addEventListener('keydown', onKey)
    document.addEventListener('selectionchange', onSelectionChange)
    document.addEventListener('pointerdown', onPointerDown, true)
    document.addEventListener('pointerup', onPointerUp, true)
    document.addEventListener('visibilitychange', saveNotes)
    try {
      const copy = myBooks.find(id)
      try {
        edition = await api.get<Edition>(`/editions/${id}`)
      } catch (e) {
        if (!copy || (e as ApiError).code !== 'offline') throw e
        if (myBooks.expired(copy)) throw new Error('Срокът за четене без интернет изтече. Свържете се, за да продължите.')
        edition = copy.edition
      }
      const mine = copy?.edition.file === edition.file ? copy : undefined
      loadingTask = openPdf(id, mine)
      pdf = await loadingTask.promise.catch((e) => {
        throw mine ? new Error('Копието не се отваря. Премахнете го от „Мои книги“ и изтеглете книгата отново.') : e
      })
      pageCount = pdf.numPages
      const saved = Number(mine && (mine.unsent || connection.offline) ? mine.position : edition.progress)
      page = saved >= 1 && saved <= pageCount ? saved : 1
      await render()
      if (mine) void myBooks.opened(id, pageCount)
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

  // Отметките и бележките са на сървъра: зареждат се, щом има връзка.
  let loaded = false
  $effect(() => {
    if (connection.offline || !pageCount || loaded) return
    loaded = true
    untrack(() => {
      void changeBookmarks(Promise.resolve())
      if (isStudent) void notes.load()
    })
  })

  onDestroy(() => {
    tracker?.stop()
    if (saveTimer) savePosition() // затворен веднага след прелистване
    clearTimeout(settleTimer)
    clearTimeout(focusTimer)
    clearTimeout(tipTimer)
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

{#snippet stamp()}
  <div class="watermark" aria-hidden="true">
    {#each Array(6) as _}<span>{watermark}</span>{/each}
  </div>
{/snippet}

<div class="reader" style:--letters={reading.size}>
  <header class="reader-bar">
    <button class="icon" aria-label="Назад" onclick={() => go(myBooks.find(id) ? '/books' : `/book/${id}`)}>←</button>
    <span class="reader-title">{edition?.title ?? ''}</span>
    <button class="icon letters" aria-pressed={reading.asText} disabled={!pageCount} title={reading.asText ? 'Към страницата' : 'Размер на шрифта'}
      aria-label="Само текстът, с избран размер на шрифта" onclick={switchView}>Аа<span class="wide">Шрифт</span></button>
    {#if reading.asText}
      <LetterSize onResize={resizeText} />
    {:else}
      <button class="icon" title="Намали страницата" aria-label="Намали страницата" disabled={zoom <= 0.5} onclick={() => zoomPage(-1)}>−</button>
      <button class="icon" title="Увеличи страницата" aria-label="Увеличи страницата" disabled={zoom >= 3} onclick={() => zoomPage(1)}>+</button>
    {/if}
  </header>
  <div class="reader-tools" role="toolbar" aria-label="Инструменти">
    {#if isStudent}
      <button aria-pressed={marked} disabled={!pageCount || connection.offline} onclick={() => (marked ? removeBookmark(String(page)) : saveBookmark(String(page), ''))}>
        <span aria-hidden="true">🔖</span> {marked ? 'Отбелязана' : 'Отбележи'}
      </button>
    {/if}
    {#if isStudent}
      <button aria-pressed={panel === 'notes'} disabled={connection.offline && panel !== 'notes'} onclick={() => openPanel('notes')}><span aria-hidden="true">📝</span> Бележки{notes.list.length ? ` (${notes.list.length})` : ''}</button>
    {/if}
    <button aria-pressed={panel === 'text'} disabled={!pageCount} onclick={() => openPanel('text')}><span aria-hidden="true">🌐</span> Превод</button>
    {#if panel !== 'text'}
      <button disabled={!pageCount} onclick={() => openPanel('text', true)}><span aria-hidden="true">🎧</span> Слушай</button>
    {/if}
    <button aria-pressed={panel === 'ai'} disabled={!pageCount || connection.offline} onclick={() => openPanel('ai')}><span aria-hidden="true">✨</span> Обясни</button>
  </div>
  {#if connection.offline && pageCount}
    <p class="muted small reader-tools" role="status">Няма връзка: отметките, бележките и ИИ ще работят, когато се свържете.</p>
  {:else if bookmarkError}
    <p class="error reader-tools" role="alert">{bookmarkError}</p>
  {/if}

  <div class="reader-body" bind:this={body}>
  <div class="reader-view">
    <!-- svelte-ignore a11y_no_static_element_interactions -->
    <!-- На телефон "десният бутон" е задържане с пръст - с него се маркира. -->
    <div class="reader-page" class:as-text={reading.asText} bind:this={viewer} oncopy={onCopy} onscroll={() => { picked = null; keep = topBlock(viewer, flow) }}
      oncontextmenu={(e) => { if (!(e instanceof PointerEvent && e.pointerType === 'touch')) e.preventDefault() }}>
      {#if error}
        <p class="error" role="alert">{error}</p>
      {:else if reading.asText}
        {#if view}<PageText {view} waiting={view.page !== page} bind:box={flow} />{/if}
      {:else}
        <div class="page-wrap">
          <canvas bind:this={canvas}></canvas>
          <div class="textLayer" bind:this={layer}></div>
          {@render stamp()}
        </div>
      {/if}
    </div>
    <!-- Текстът се плъзга под водния знак - знакът е винаги на екрана. -->
    {#if reading.asText}{@render stamp()}{/if}
    <div role="status">
      {#if tip}<button class="tip" onclick={switchView}><b>Аа</b> По-едри букви, без да плъзгате настрани</button>{/if}
    </div>
  </div>

  {#if panel === 'notes'}
    <NotesPanel {notes} {source} {bookmarks} {page} bind:tab={notesTab} onShowQuote={showQuote} onGoTo={goTo} onNote={saveBookmark} onRemove={removeBookmark} onClose={() => (panel = 'none')} />
  {:else if panel === 'ai'}
    <AiPanel edition={id} {topic} {getText} onResize={resizeText} onSave={isStudent ? saveAnswer : null} onClose={() => (panel = 'none')} />
  {:else if panel === 'text'}
    <ReadingPanel {page} {pageCount} {getText} {playOnOpen} onResize={resizeText} onGoTo={goTo} onListening={() => tracker?.touch()} onClose={() => (panel = 'none')} />
  {/if}
  </div>

  {#if picked}
    <SelectionCard {picked} canQuote={isStudent && !connection.offline} canExplain={!connection.offline} onQuote={quotePicked} onExplain={explainPicked} onClose={closeCard} />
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
