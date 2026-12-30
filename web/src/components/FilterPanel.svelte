<script lang="ts">
  // Панелът с филтри. На компютър е колона вляво от резултатите, на
  // телефон - в лист, който се плъзга отдолу (вж. Search.svelte).
  // Всяка промяна веднага връща новите филтри (onChange) - адресът се
  // сменя и търсенето се обновява.
  //
  // Групите са <details>: отварят се и се затварят без нито ред JavaScript
  // и работят с клавиатура и екранен четец.
  import type { Category, Facets, Resource, SearchSource } from '../lib/types'
  import {
    activeSources,
    fieldLabels,
    freeEngines,
    langLabels,
    searchesLibrary,
    typeLabels,
    type SearchFilters,
  } from '../lib/searchFilters'

  let {
    filters,
    facets,
    categories,
    resources,
    sources,
    onChange,
  }: {
    filters: SearchFilters
    facets: Facets
    categories: Category[]
    resources: Resource[]
    sources: SearchSource[]
    onChange: (f: SearchFilters) => void
  } = $props()

  // Панелът е на страницата два пъти (колона + лист за телефон).
  // Радиобутоните с еднакво име са ЕДНА група в целия документ, затова
  // всеки панел има свое уникално име ($props.id()).
  const uid = $props.id()
  let showAllFields = $state(false)
  const thisYear = new Date().getFullYear()
  const numberBg = (n: number) => n.toLocaleString('bg-BG')

  // Промяна на един филтър: копие на всички + новата стойност.
  function set(patch: Partial<SearchFilters>) {
    onChange({ ...filters, ...patch })
  }

  function toggle<T>(values: T[], value: T): T[] {
    return values.includes(value) ? values.filter((v) => v !== value) : [...values, value]
  }

  // Показваме само филтрите, които някоя от питаните бази може да спази.
  const active = $derived(activeSources(filters, sources))
  const can = (filter: string) => active.some((s) => s.filters.includes(filter))
  const types = $derived(Object.entries(typeLabels).filter(([key]) => active.some((s) => s.types.includes(key))))
  // Базите, в които се търси оттук, и тези, които само се отварят.
  const live = $derived(sources.filter((s) => s.ready || resources.some((r) => r.live === s.key)))
  const links = $derived(resources.filter((r) => !r.live))

  // Броячите са от OpenAlex (undefined = не са известни).
  const typeCount = (key: string) => facets.type?.find((f) => f.key === key)?.count
  // Областите: подредени по брой резултати; без броячи - всички по азбучен ред.
  const fieldOptions = $derived.by(() => {
    if (facets.field?.length)
      return facets.field
        .map((f) => ({ id: Number(f.key), count: f.count }))
        .filter((f) => f.id in fieldLabels)
    return Object.keys(fieldLabels)
      .map((id) => ({ id: Number(id), count: undefined as number | undefined }))
      .sort((a, b) => fieldLabels[a.id].localeCompare(fieldLabels[b.id], 'bg'))
  })
  // Избраните области се виждат винаги, дори да не са в първите 8.
  const visibleFields = $derived(
    showAllFields ? fieldOptions : fieldOptions.filter((f, i) => i < 8 || filters.fields.includes(f.id)),
  )

  function yearInput(which: 'from' | 'to', value: string) {
    const n = Number(value)
    set({ [which]: n >= 1000 && n <= 2100 ? n : 0 })
  }
</script>

<div class="filter-panel">
  <details open>
    <summary>Къде да търся</summary>
    <div class="options">
      <label><input type="radio" name={`source-${uid}`} checked={filters.source === 'all'} onchange={() => set({ source: 'all' })} /> Навсякъде</label>
      <label><input type="radio" name={`source-${uid}`} checked={filters.source === 'library'} onchange={() => set({ source: 'library' })} /> Нашата библиотека</label>
      <label><input type="radio" name={`source-${uid}`} checked={filters.source === 'world'} onchange={() => set({ source: 'world' })} /> Другите бази</label>
      <span class="group-note">Само в една база</span>
      {#each live as s (s.key)}
        <label><input type="radio" name={`source-${uid}`} checked={filters.source === s.key} onchange={() => set({ source: s.key })} /> {s.name}{s.ready ? '' : ' ↗'}</label>
      {/each}
      {#each links as r (r.id)}
        <label><input type="radio" name={`source-${uid}`} checked={filters.source === `db:${r.id}`} onchange={() => set({ source: `db:${r.id}` })} /> {r.name} ↗</label>
      {/each}
      {#each freeEngines as e (e.key)}
        <label><input type="radio" name={`source-${uid}`} checked={filters.source === `ext:${e.key}`} onchange={() => set({ source: `ext:${e.key}` })} /> {e.name} ↗</label>
      {/each}
    </div>
  </details>

  {#if types.length}
    <details open>
      <summary>Вид</summary>
      <div class="options">
        {#each types as [key, label] (key)}
          {@const count = typeCount(key)}
          <label>
            <input type="checkbox" checked={filters.types.includes(key)} onchange={() => set({ types: toggle(filters.types, key) })} />
            <span class="grow">{label}</span>
            {#if count}<span class="count" title="Брой в OpenAlex">{numberBg(count)}</span>{/if}
          </label>
        {/each}
      </div>
    </details>
  {/if}

  {#if searchesLibrary(filters) || can('year')}
    <details open>
      <summary>Година</summary>
      <div class="years">
        <input type="number" inputmode="numeric" min="1000" max="2100" placeholder="от" aria-label="От година"
          value={filters.from || ''} onchange={(e) => yearInput('from', e.currentTarget.value)} />
        <span>–</span>
        <input type="number" inputmode="numeric" min="1000" max="2100" placeholder="до" aria-label="До година"
          value={filters.to || ''} onchange={(e) => yearInput('to', e.currentTarget.value)} />
      </div>
      <div class="quick">
        <button type="button" class="chip" class:active={filters.from === thisYear - 4 && !filters.to} onclick={() => set({ from: thisYear - 4, to: 0 })}>Последните 5 г.</button>
        <button type="button" class="chip" class:active={filters.from === thisYear - 9 && !filters.to} onclick={() => set({ from: thisYear - 9, to: 0 })}>10 г.</button>
      </div>
    </details>
  {/if}

  {#if can('field')}
    <details open>
      <summary>Научна област</summary>
      <div class="options">
        {#each visibleFields as f (f.id)}
          <label>
            <input type="checkbox" checked={filters.fields.includes(f.id)} onchange={() => set({ fields: toggle(filters.fields, f.id) })} />
            <span class="grow">{fieldLabels[f.id]}</span>
            {#if f.count !== undefined}<span class="count" title="Брой в OpenAlex">{numberBg(f.count)}</span>{/if}
          </label>
        {/each}
        {#if fieldOptions.length > 8}
          <button type="button" class="link left" onclick={() => (showAllFields = !showAllFields)}>
            {showAllFields ? 'По-малко' : `Всички ${fieldOptions.length}`}
          </button>
        {/if}
      </div>
    </details>
  {/if}

  {#if can('lang')}
    <details>
      <summary>Език</summary>
      <div class="options">
        {#each Object.entries(langLabels) as [key, label] (key)}
          <label><input type="checkbox" checked={filters.langs.includes(key)} onchange={() => set({ langs: toggle(filters.langs, key) })} /> {label}</label>
        {/each}
      </div>
    </details>
  {/if}

  {#if can('oa') || can('uni')}
    <details open>
      <summary>Достъп и автори</summary>
      <div class="options">
        {#if can('oa')}<label><input type="checkbox" checked={filters.oa} onchange={() => set({ oa: !filters.oa })} /> Само свободен пълен текст</label>{/if}
        {#if can('uni')}<label><input type="checkbox" checked={filters.uni} onchange={() => set({ uni: !filters.uni })} /> Само от Тракийски университет</label>{/if}
      </div>
    </details>
  {/if}

  {#if searchesLibrary(filters)}
    <details open={filters.source === 'library'}>
      <summary>В нашата библиотека</summary>
      <div class="options">
        <label class="stacked">Категория
          <select value={filters.category} onchange={(e) => set({ category: Number(e.currentTarget.value) })}>
            <option value={0}>Всички</option>
            {#each categories as c (c.id)}<option value={c.id}>{c.name}</option>{/each}
          </select>
        </label>
        <label class="stacked">Формат
          <select value={filters.format} onchange={(e) => set({ format: e.currentTarget.value })}>
            <option value="">Всички</option>
            <option value="pdf">PDF</option>
            <option value="epub">EPUB</option>
          </select>
        </label>
      </div>
    </details>
  {/if}
</div>
