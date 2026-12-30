<script module lang="ts">
  let lastTyped = '' // за да не се губи написаното, когато се върне от книга
</script>

<script lang="ts">
  // „Търсене“: едно поле, много места наведнъж.
  //  - книгите от нашата библиотека. Преди да се търси, се разглеждат по
  //    категории, а докато се пише, списъкът се стеснява сам;
  //  - другите бази (OpenAlex, Scopus, Web of Science, ProQuest, PubMed) - след
  //    „Търси“. В тях търси нашият сървър, на живо, а резултатите се сливат в
  //    един списък (lib/mergeResults.ts);
  //  - останалите бази от списъка на библиотекаря - отварят се с готовата
  //    заявка.
  // Всяка база се пита отделно и едновременно с другите: бавната или
  // недостъпната не спира останалите. Кое откъде е, показва знакът до него
  // (components/Origin.svelte).
  //
  // Филтрите са в адреса (вж. lib/searchFilters.ts): всяка промяна сменя
  // адреса, а смяната на адреса пуска ново търсене.
  import { untrack } from 'svelte'
  import { accessGuides } from '../lib/accessGuides'
  import { api, type ApiError } from '../lib/api'
  import { connection } from '../lib/connection.svelte'
  import { mergeResults, type MergedWork, type SourceResults } from '../lib/mergeResults'
  import { aboutText } from '../lib/questionText'
  import { askPath, go } from '../lib/router.svelte'
  import {
    activeCount,
    activeSources,
    emptyFilters,
    fieldLabels,
    filtersToParams,
    freeEngines,
    langLabels,
    relevant,
    searchPath,
    searchesLibrary,
    typeLabels,
    type SearchFilters,
  } from '../lib/searchFilters'
  import type { Category, Edition, Facets, FoundPage, Resource, SearchSource, SourceKey } from '../lib/types'
  import AccessHelp from '../components/AccessHelp.svelte'
  import AccessSteps from '../components/AccessSteps.svelte'
  import BookCard from '../components/BookCard.svelte'
  import DatabasesInfo from '../components/DatabasesInfo.svelte'
  import FilterPanel from '../components/FilterPanel.svelte'
  import Origin from '../components/Origin.svelte'

  let { q, filters }: { q: string; filters: SearchFilters } = $props()

  const PageSize = 20 // колкото връща и разрешава сървърът
  const MaxPage = 50
  const Patience = 2500 // мс: колко чакаме най-бавната база, преди да покажем другите
  const FirstCategories = 5
  const BooksStep = 30 // по колко наши книги се показват при разглеждане

  // Докъде е стигнала една база.
  interface Answer {
    state: 'loading' | 'done' | 'error'
    total: number
    counted: boolean // верен ли е броят
    page: number // последната получена страница
    error: string
    code: string
  }

  let input = $state('')
  // Нашата библиотека
  let typed = $state('') // каквото се пише, преди да е натиснато „Търси“
  let local = $state<Edition[]>([])
  let localState = $state<'idle' | 'loading' | 'done' | 'error'>('idle')
  let showAllLocal = $state(false)
  let shownBooks = $state(BooksStep)
  let showAllCategories = $state(false)
  // Научните бази
  let sources = $state.raw<SearchSource[] | null>(null) // null = още не знаем кои са
  let answers = $state<Record<SourceKey, Answer>>({})
  let batches = $state.raw<SourceResults[][]>([]) // "порциите" в реда, в който са показани
  let facets = $state.raw<Facets>({})
  let expanded = $state<Record<string, boolean>>({})
  // Справочни данни за филтрите
  let resources = $state<Resource[]>([])
  let categories = $state<Category[]>([])
  let copied = $state(false)
  let sheet = $state<HTMLDialogElement>()
  let searchId = 0 // за да се пренебрегнат отговори от по-старо търсене

  const numberBg = (n: number) => n.toLocaleString('bg-BG')
  // "790 хил." - в малките бутони на базите точният брой не се побира.
  const short = new Intl.NumberFormat('bg-BG', { notation: 'compact' })
  const fill = (template: string) => template.replace('{q}', encodeURIComponent(q))
  const nameOf = (key: SourceKey) => sources?.find((s) => s.key === key)?.name ?? key
  const authorsOf = (w: MergedWork) =>
    w.authors.join(', ') + (w.firstAuthorOnly ? ' (първи автор)' : w.moreAuthors ? ' и др.' : '')

  // Филтрите, които важат за избраното място, и базите, които питаме.
  const f = $derived(relevant(filters, sources ?? []))
  const active = $derived(activeSources(f, sources ?? []))
  const works = $derived(batches.reduce((shown, lists) => mergeResults(lists, f.sort, shown), [] as MergedWork[]))
  const loading = $derived(active.some((s) => answers[s.key]?.state === 'loading'))
  const failed = $derived(active.filter((s) => answers[s.key]?.state === 'error'))
  const withMore = $derived(
    active.filter((s) => {
      const a = answers[s.key]
      return a?.state === 'done' && a.page < MaxPage && a.page * PageSize < a.total
    }),
  )
  // Бутоните с базите: и тези, които само се отварят, докато няма ключ за тях.
  const sourceChips = $derived((sources ?? []).filter((s) => s.ready || resources.some((r) => r.live === s.key)))
  const localShown = $derived(!q ? local.slice(0, shownBooks) : f.source === 'all' && !showAllLocal ? local.slice(0, 3) : local)
  // При много категории: първите няколко + бутон с броя на останалите.
  // Избраната се вижда винаги.
  const visibleCategories = $derived(
    showAllCategories || categories.length <= FirstCategories + 1
      ? categories
      : categories.filter((c, i) => i < FirstCategories || c.id === filters.category),
  )

  // Избраната база, ако не можем да търсим в нея оттук: отваряме я със
  // заявката.
  const external = $derived.by(() => {
    const engine = freeEngines.find((x) => `ext:${x.key}` === f.source)
    if (engine) return { name: engine.name, url: '', searchUrl: engine.searchUrl, live: '' }
    if (active.length && !failed.length) return null
    return resources.find((r) => `db:${r.id}` === f.source || (r.live && r.live === f.source)) ?? null
  })

  // Избраните филтри като "чипове" с ✕ (всеки маха само своя филтър).
  // Избраната научна база си има свой бутон - вж. sourceChips.
  const chips = $derived.by(() => {
    const list: { label: string; without: Partial<SearchFilters> }[] = []
    if (f.source === 'library') list.push({ label: 'Само нашата библиотека', without: { source: 'all' } })
    if (f.source === 'world') list.push({ label: 'Само другите бази', without: { source: 'all' } })
    if (external && f.source.includes(':')) list.push({ label: external.name, without: { source: 'all' } })
    for (const t of f.types) list.push({ label: typeLabels[t], without: { types: f.types.filter((x) => x !== t) } })
    for (const id of f.fields) list.push({ label: fieldLabels[id], without: { fields: f.fields.filter((x) => x !== id) } })
    for (const l of f.langs) list.push({ label: langLabels[l], without: { langs: f.langs.filter((x) => x !== l) } })
    if (f.from || f.to)
      list.push({
        label: f.from && f.to ? `${f.from}–${f.to}` : f.from ? `от ${f.from}` : `до ${f.to}`,
        without: { from: 0, to: 0 },
      })
    if (f.oa) list.push({ label: 'Свободен пълен текст', without: { oa: false } })
    if (f.uni) list.push({ label: 'Тракийски университет', without: { uni: false } })
    if (f.category)
      list.push({ label: categories.find((c) => c.id === f.category)?.name ?? 'Категория', without: { category: 0 } })
    if (f.format) list.push({ label: f.format.toUpperCase(), without: { format: '' } })
    return list
  })

  function apply(next: SearchFilters) {
    go(searchPath(q, next))
  }

  function submit(event?: SubmitEvent) {
    event?.preventDefault()
    const text = input.trim()
    if (!text) return
    lastTyped = ''
    go(searchPath(text, filters))
  }

  // Нашите книги се търсят, докато се пише (с пауза от 300 мс). Другите бази
  // имат дневни лимити - те чакат „Търси“.
  let typingTimer: number | undefined
  function onInput() {
    const text = input.trim()
    clearTimeout(typingTimer)
    if (q && !text) go(searchPath('', filters)) // изчистено поле - обратно към разглеждането
    else if (!q) typingTimer = window.setTimeout(() => (typed = lastTyped = text), 300)
  }

  function params(page: number) {
    const p = filtersToParams(f)
    p.set('q', q)
    p.set('page', String(page))
    return p
  }

  // Какво да се поиска от нашата библиотека; null = тя не участва.
  const wantedBooks = $derived.by(() => {
    if (!searchesLibrary(f)) return null
    const p = new URLSearchParams()
    if (q || typed) p.set('q', q || typed)
    for (const key of ['category', 'format', 'from', 'to'] as const) if (f[key]) p.set(key, String(f[key]))
    return p.toString()
  })

  let localId = 0
  async function loadLocal(wanted: string) {
    const id = ++localId
    localState = 'loading'
    try {
      const found = await api.get<Edition[]>(`/editions?${wanted}`)
      if (id !== localId) return
      local = found
      localState = 'done'
    } catch {
      if (id === localId) localState = 'error'
    }
  }

  // Пита базите едновременно, всяка за следващата ѝ страница. Показваме
  // намереното, щом отговорят всички или мине Patience, а закъснелите се
  // добавят отдолу - списъкът не се размества, докато го четат. Само при
  // подредба по година или цитирания и те влизат на мястото си.
  async function ask(id: number, asked: SearchSource[]) {
    let waiting: SourceResults[] = []
    let patient = true
    let shown = false
    const show = () => {
      if (id !== searchId || !waiting.length) return
      batches = shown && f.sort ? [...batches.slice(0, -1), [...batches[batches.length - 1], ...waiting]] : [...batches, waiting]
      waiting = []
      shown = true
    }
    const timer = setTimeout(() => {
      patient = false
      show()
    }, Patience)
    await Promise.all(
      asked.map(async (s) => {
        const { total = 0, counted = true, page = 0 } = answers[s.key] ?? {}
        answers[s.key] = { state: 'loading', total, counted, page, error: '', code: '' }
        try {
          const r = await api.get<FoundPage>(`/search/${s.key}?${params(page + 1)}`)
          if (id !== searchId) return
          answers[s.key] = { state: 'done', total: r.total, counted: r.counted !== false, page: page + 1, error: '', code: '' }
          if (r.facets && page === 0) facets = r.facets
          waiting.push({ source: s.key, results: r.results })
          if (!patient) show()
        } catch (e) {
          if (id !== searchId) return
          const { message, code } = e as ApiError
          answers[s.key] = { state: 'error', total, counted, page, error: message, code }
        }
      }),
    )
    clearTimeout(timer)
    show()
  }

  // Отказ, който повторен опит няма да промени (вж. SourceError на сървъра).
  const isFinal = (code: string) => ['filters', 'query', 'network', 'key'].includes(code)

  // Ново търсене в другите бази при всяка промяна на адреса (заявка или
  // филтри). untrack - ефектът следи само трите неща, прочетени преди него.
  $effect(() => {
    const query = q
    void f
    const known = sources
    untrack(() => {
      const id = ++searchId
      answers = {}
      batches = []
      facets = {}
      expanded = {}
      copied = false
      if (query && known) void ask(id, active)
    })
  })

  // Нашите книги: и при разглеждане, без нищо написано. Докато дойдат новите,
  // старите остават - списъкът не примигва при всяка буква.
  $effect(() => {
    const wanted = wantedBooks
    if (connection.offline) return // върне ли се връзката, се зареждат сами
    untrack(() => {
      showAllLocal = false
      shownBooks = BooksStep
      if (wanted !== null) void loadLocal(wanted)
    })
  })
  $effect(() => {
    input = q || lastTyped
    typed = q ? '' : lastTyped
  })

  let listsAsked = false
  $effect(() => {
    if (connection.offline || listsAsked) return
    listsAsked = true
    // Не дойде ли списъкът с бази, търсим само в библиотеката.
    api.get<SearchSource[]>('/search').then((s) => (sources = s)).catch(() => {
      sources = []
      listsAsked = false // пак, щом има връзка
    })
    api.get<Resource[]>('/resources').then((r) => (resources = r)).catch(() => {})
    api.get<Category[]>('/categories').then((c) => (categories = c)).catch(() => {})
  })

  // Лист с филтри на телефон: <dialog> сам пази фокуса, затваря се с Esc
  // и затъмнява фона - не ни трябва библиотека за модални прозорци.
  function closeOnBackdrop(e: MouseEvent) {
    if (e.target === sheet) sheet?.close()
  }
</script>

<div class="search-page">
  <form class="search-row" onsubmit={submit}>
    <input type="search" placeholder="Заглавие, автор, тема, ISBN, DOI…" bind:value={input} oninput={onInput} aria-label="Търсене" />
    <button class="primary">Търси</button>
  </form>
  <div class="chips">
    <DatabasesInfo {resources} />
    <AccessHelp {resources} />
  </div>

  {#if !q}
    <section class="stack">
      <h3 class="origin-title"><Origin ours={true} /> Нашата библиотека{localState === 'done' ? ` (${local.length})` : ''}</h3>
      {#if categories.length}
        <div class="chips" role="group" aria-label="Категории">
          <button class="chip" class:active={!filters.category} onclick={() => apply({ ...filters, category: 0 })}>Всички</button>
          {#each visibleCategories as c (c.id)}
            <button class="chip" class:active={filters.category === c.id}
              onclick={() => apply({ ...filters, category: filters.category === c.id ? 0 : c.id })}>{c.name}</button>
          {/each}
          {#if categories.length > FirstCategories + 1}
            <button class="chip more" aria-expanded={showAllCategories} onclick={() => (showAllCategories = !showAllCategories)}>
              {showAllCategories ? 'По-малко ▴' : `Още ${categories.length - visibleCategories.length} ▾`}
            </button>
          {/if}
        </div>
      {/if}
      {#if typed}
        <button class="elsewhere" onclick={() => submit()}>🌐 Търси „{typed}“ и в другите бази</button>
      {/if}
      {#if connection.offline}
        <a class="button primary" href="#/books">📚 Към изтеглените книги</a>
      {:else if localState === 'error'}
        <p class="error">Списъкът с книгите не може да се зареди.</p>
      {:else if localState === 'done' && !local.length}
        <p class="muted">Няма такава книга в нашата библиотека.</p>
        {#if typed}<a href={`#${askPath(`Търся: ${typed.slice(0, 200)}`)}`}>💬 Питай библиотеката за „{typed}“</a>{/if}
      {:else if !local.length}
        <p class="muted">Зареждане…</p>
      {:else}
        <ul class="grid-list">
          {#each localShown as e (e.id)}<li><BookCard edition={e} /></li>{/each}
        </ul>
        {#if local.length > localShown.length}
          <button onclick={() => (shownBooks += BooksStep)}>Още книги ({local.length - localShown.length})</button>
        {/if}
      {/if}
    </section>
  {:else}
    <div class="search-layout">
      <!-- На компютър: колона; на телефон е скрита и се показва в листа. -->
      <aside class="filters-aside" aria-label="Филтри">
        <FilterPanel {filters} {facets} {categories} {resources} sources={sources ?? []} onChange={apply} />
      </aside>

      <section class="results">
        <div class="results-bar">
          <button class="filters-button" onclick={() => sheet?.showModal()}>
            ⚙ Филтри{activeCount(f) ? ` (${activeCount(f)})` : ''}
          </button>
          {#if active.length}
            <select value={f.sort} onchange={(e) => apply({ ...filters, sort: e.currentTarget.value })} aria-label="Подредба">
              <option value="">Най-подходящи</option>
              <option value="newest">Най-нови</option>
              {#if active.some((s) => s.filters.includes('cited'))}<option value="cited">Най-цитирани</option>{/if}
            </select>
          {/if}
        </div>

        {#if chips.length}
          <div class="active-chips" aria-label="Избрани филтри">
            {#each chips as c (c.label)}
              <button class="chip active" onclick={() => apply({ ...filters, ...c.without })} aria-label={`Махни филтъра ${c.label}`}>
                {c.label} ✕
              </button>
            {/each}
            <button class="link" onclick={() => apply({ ...emptyFilters(), sort: filters.sort })}>Изчисти всички</button>
          </div>
        {/if}

        {#if searchesLibrary(f)}
          <section class="stack">
            <h3 class="origin-title"><Origin ours={true} /> Нашата библиотека{localState === 'done' ? ` (${local.length})` : ''}</h3>
            {#if localState === 'error'}
              <p class="error">Списъкът с книгите не може да се зареди.</p>
            {:else if localState !== 'done'}
              <p class="muted">Търсене…</p>
            {:else if local.length === 0}
              <p class="muted">Няма такава книга в нашата библиотека.</p>
            {:else}
              <ul class="grid-list">
                {#each localShown as e (e.id)}<li><BookCard edition={e} /></li>{/each}
              </ul>
              {#if local.length > localShown.length}
                <button class="link left" onclick={() => (showAllLocal = true)}>Покажи всички {local.length}</button>
              {/if}
            {/if}
          </section>
        {/if}

        {#if f.source !== 'library'}
          <section class="stack">
            <h3 class="origin-title"><Origin ours={false} /> Други бази</h3>
            <!-- Коя база колко намери. Натискане = само в нея, пак = навсякъде. -->
            <div class="source-chips" aria-label="Бази">
              {#each sourceChips as s (s.key)}
                {@const a = answers[s.key]}
                <button class="chip" class:active={f.source === s.key} class:silent={!s.ready || a?.state === 'error'}
                  aria-pressed={f.source === s.key}
                  onclick={() => apply({ ...filters, source: f.source === s.key ? 'all' : s.key })}>
                  {s.name}{#if !s.ready}&nbsp;↗{:else if a?.state === 'loading'}…{:else if a?.state === 'error'}&nbsp;–{:else if a?.counted}<span class="count">{short.format(a.total)}</span>{/if}
                </button>
              {/each}
            </div>
            {#if failed.length}
              <p class={external ? 'error' : 'muted small'} role="status">
                {#each failed as s (s.key)}
                  {answers[s.key].error}
                  {#if !isFinal(answers[s.key].code)}<button class="link" onclick={() => ask(searchId, [s])}>Опитай пак</button>{/if}{' '}
                {/each}
              </p>
            {/if}

            {#if external}
              <!-- Базата не позволява (или още не е включено) търсене оттук. -->
              <div class="card external">
                <strong>{external.name}</strong>
                {#if external.searchUrl}
                  <p class="muted">Резултатите се отварят в {external.name}.</p>
                  <a class="button primary" href={fill(external.searchUrl)} target="_blank" rel="noopener noreferrer">
                    Търси „{q}“ в {external.name} ↗
                  </a>
                {:else}
                  <p class="muted">
                    {#if !active.length && !f.source.includes(':')}Библиотеката още не е включила търсенето в тази база оттук.{/if}
                    Заявката ще бъде копирана – поставете я в търсачката на базата (Ctrl+V или „Постави“ на телефон).
                  </p>
                  {#if /^https:\/\//i.test(external.url)}
                    <a class="button primary" href={external.url} target="_blank" rel="noopener noreferrer" data-reopen
                      onclick={() => { navigator.clipboard?.writeText(q).catch(() => {}); copied = true }}>
                      Копирай „{q}“ и отвори {external.name} ↗
                    </a>
                  {/if}
                  {#if copied}<p class="ok small">Заявката е копирана.</p>{/if}
                  {@const guide = accessGuides[external.live]}
                  {#if guide}
                    <p class="muted small">От мрежата на университета базата се отваря без парола.</p>
                    <details class="access">
                      <summary>Как да вляза от вкъщи?</summary>
                      <AccessSteps {guide} />
                    </details>
                  {:else}
                    <p class="muted small">Абонаментните бази работят от мрежата на университета.</p>
                  {/if}
                {/if}
              </div>
            {/if}

            {#if works.length}
              {#if /[а-яё]/i.test(q)}
                <!-- На кирилица базите намират основно руски и украински публикации. -->
                <p class="muted small">Повечето научни публикации са на английски – опитайте и с английски термини.</p>
              {/if}
              <ul class="list">
                {#each works as w (w.key)}
                  <li class="card work">
                    <Origin ours={false} />
                    {#if typeLabels[w.type] || w.openAccess}
                      <span class="badges">
                        {#if typeLabels[w.type]}<span class="tag">{typeLabels[w.type]}</span>{/if}
                        {#if w.openAccess}<span class="tag oa">Свободен достъп</span>{/if}
                      </span>
                    {/if}
                    <strong>{w.title || 'Без заглавие'}</strong>
                    <span class="muted small">{authorsOf(w)}</span>
                    <span class="small">{[w.venue, w.year || ''].filter(Boolean).join(' · ')}</span>
                    {#if expanded[w.key] && w.abstract}<p class="abstract">{w.abstract}</p>{/if}
                    <span class="actions">
                      {#if w.fullTextUrl}<a href={w.fullTextUrl} target="_blank" rel="noopener noreferrer">Пълен текст ↗</a>{/if}
                      {#if w.doi}<a href={w.doi} target="_blank" rel="noopener noreferrer">При издателя ↗</a>{/if}
                      {#if w.abstract}
                        <button class="link" onclick={() => (expanded[w.key] = !expanded[w.key])}>
                          {expanded[w.key] ? 'Скрий резюмето' : 'Резюме'}
                        </button>
                      {/if}
                      <!-- Без свободен пълен текст: библиотеката може да има
                           достъп или да каже откъде се взема. -->
                      {#if !w.fullTextUrl}
                        <a href={`#${askPath(aboutText(w.title, w.authors[0], w.year, w.doi))}`}>Питай библиотеката</a>
                      {/if}
                    </span>
                    <!-- Базите искат всеки резултат да сочи към записа си в тях.
                         И броят на цитиранията е различен във всяка. -->
                    <span class="records small">
                      {#each w.records as r (r.source)}
                        <span>
                          <a href={r.url || w.doi} target="_blank" rel="noopener noreferrer">{nameOf(r.source)}</a>{r.citedBy
                            ? ` · ${numberBg(r.citedBy)} ${r.citedBy === 1 ? 'цитиране' : 'цитирания'}`
                            : ''}
                        </span>
                      {/each}
                    </span>
                  </li>
                {/each}
              </ul>
              {#if withMore.length || loading}
                <button onclick={() => ask(searchId, withMore)} disabled={loading}>
                  {loading ? 'Зареждане…' : 'Още резултати'}
                </button>
              {/if}
            {:else if loading || !sources}
              <p class="muted">Търсене…</p>
            {:else if active.some((s) => answers[s.key]?.state === 'done')}
              <p class="muted">
                Няма резултати. Опитайте с други думи или с по-малко филтри, или
                <a href={`#${askPath(`Търся: ${q.slice(0, 200)}`)}`}>питайте библиотеката</a>.
              </p>
            {:else if !sources.length}
              <p class="error">Научните бази не отговарят.</p>
            {/if}
          </section>
        {/if}
      </section>
    </div>

    <!-- svelte-ignore a11y_click_events_have_key_events, a11y_no_noninteractive_element_interactions -->
    <dialog class="sheet" bind:this={sheet} onclick={closeOnBackdrop} aria-label="Филтри">
      <div class="sheet-head">
        <strong>Филтри</strong>
        <button class="icon" onclick={() => sheet?.close()} aria-label="Затвори">✕</button>
      </div>
      <div class="sheet-body">
        <FilterPanel {filters} {facets} {categories} {resources} sources={sources ?? []} onChange={apply} />
      </div>
      <div class="sheet-foot">
        <button class="link" onclick={() => apply({ ...emptyFilters(), sort: filters.sort })}>Изчисти</button>
        <button class="primary" onclick={() => sheet?.close()}>Покажи резултатите</button>
      </div>
    </dialog>
  {/if}
</div>
