<script lang="ts">
  import { onMount } from 'svelte'
  import { api } from '../lib/api'
  import { askPath, go } from '../lib/router.svelte'
  import type { Category, Edition } from '../lib/types'

  let text = $state('')
  let categoryId = $state(0)
  let categories = $state<Category[]>([])
  let showAllCategories = $state(false)
  let editions = $state<Edition[]>([])
  let loading = $state(true)
  let error = $state('')
  let timer: number | undefined

  async function load() {
    loading = true
    error = ''
    const params = new URLSearchParams()
    if (text.trim()) params.set('q', text.trim())
    if (categoryId) params.set('category', String(categoryId))
    try {
      editions = await api.get<Edition[]>(`/editions?${params}`)
    } catch (e) {
      error = (e as Error).message
    } finally {
      loading = false
    }
  }

  // При много категории: първите 5 + бутон с броя на останалите. Преди беше
  // един ред с плъзгане встрани и никой не разбираше, че има още.
  const FIRST = 5
  const visibleCategories = $derived(
    showAllCategories || categories.length <= FIRST + 1
      ? categories
      : categories.filter((c, i) => i < FIRST || c.id === categoryId), // избраната се вижда винаги
  )

  // Търсене докато се пише - но не на всеки клавиш (300 ms пауза).
  function onInput() {
    clearTimeout(timer)
    timer = window.setTimeout(load, 300)
  }

  function pickCategory(id: number) {
    categoryId = categoryId === id ? 0 : id
    load()
  }

  onMount(async () => {
    load()
    try {
      categories = await api.get<Category[]>('/categories')
    } catch {
      /* категориите не са задължителни за търсенето */
    }
  })
</script>

<div class="stack">
  <input type="search" placeholder="Търсене по заглавие, автор, ISBN…" bind:value={text} oninput={onInput} />
  {#if categories.length}
    <div class="chips" role="group" aria-label="Категории">
      <button class="chip" class:active={categoryId === 0} onclick={() => pickCategory(0)}>Всички</button>
      {#each visibleCategories as c (c.id)}
        <button class="chip" class:active={categoryId === c.id} onclick={() => pickCategory(c.id)}>{c.name}</button>
      {/each}
      {#if categories.length > FIRST + 1}
        <button class="chip more" aria-expanded={showAllCategories} onclick={() => (showAllCategories = !showAllCategories)}>
          {showAllCategories ? 'По-малко ▴' : `Още ${categories.length - visibleCategories.length} ▾`}
        </button>
      {/if}
    </div>
  {/if}

  {#if text.trim()}
    <button class="link left" onclick={() => go(`/search/${encodeURIComponent(text.trim())}`)}>
      🔎 Търси „{text.trim()}“ навсякъде – и в световната литература
    </button>
  {/if}

  {#if error}
    <p class="error" role="alert">{error}</p>
  {:else if loading && editions.length === 0}
    <p class="muted">Зареждане…</p>
  {:else if editions.length === 0}
    <p class="muted">Няма намерени издания.</p>
    {#if text.trim()}<a href={`#${askPath(`Търся: ${text.trim().slice(0, 200)}`)}`}>💬 Питай библиотеката за „{text.trim()}“</a>{/if}
  {:else}
    <ul class="grid-list">
      {#each editions as e (e.id)}
        <li>
          <button class="book" onclick={() => go(`/book/${e.id}`)}>
            <span class="cover" data-format={e.format}>{e.formatName}</span>
            <span class="info">
              <strong>{e.title}</strong>
              <span class="muted">{e.author || 'Неизвестен автор'}{e.year ? ` · ${e.year}` : ''}</span>
              {#if e.category}<span class="tag">{e.category}</span>{/if}
            </span>
          </button>
        </li>
      {/each}
    </ul>
  {/if}
</div>
