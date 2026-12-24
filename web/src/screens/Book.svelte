<script lang="ts">
  import { onMount } from 'svelte'
  import { api, humanSize } from '../lib/api'
  import { aboutText } from '../lib/questionText'
  import { askPath, go } from '../lib/router.svelte'
  import type { Edition } from '../lib/types'

  let { id }: { id: number } = $props()
  let edition = $state<Edition | null>(null)
  let error = $state('')

  onMount(async () => {
    try {
      edition = await api.get<Edition>(`/editions/${id}`)
    } catch (e) {
      error = (e as Error).message
    }
  })
</script>

{#if error}
  <p class="error" role="alert">{error}</p>
{:else if edition}
  <article class="stack">
    <div class="detail-head">
      <span class="cover big" data-format={edition.format}>{edition.formatName}</span>
      <div>
        <h2>{edition.title}</h2>
        <p class="muted">{edition.author || 'Неизвестен автор'}</p>
        {#if edition.category}<span class="tag">{edition.category}</span>{/if}
      </div>
    </div>

    {#if edition.readable}
      <button class="primary" onclick={() => go(`/read/${edition!.id}`)}>
        {edition.progress ? `Продължи от стр. ${edition.progress}` : 'Чети'}
      </button>
    {:else}
      <p class="muted">Форматът {edition.formatName} още не може да се чете в приложението (предстои EPUB).</p>
    {/if}

    {#if edition.description}<p>{edition.description}</p>{/if}
    <dl class="facts">
      {#if edition.year}<dt>Година</dt><dd>{edition.year}</dd>{/if}
      {#if edition.publisher}<dt>Издател</dt><dd>{edition.publisher}</dd>{/if}
      {#if edition.isbn}<dt>ISBN</dt><dd>{edition.isbn}</dd>{/if}
      {#if edition.language}<dt>Език</dt><dd>{edition.language}</dd>{/if}
      <dt>Файл</dt><dd>{edition.formatName}, {humanSize(edition.size)}</dd>
    </dl>
    <a href={`#${askPath(aboutText(edition.title, edition.author, edition.year))}`}>💬 Питай библиотеката за тази книга</a>
  </article>
{:else}
  <p class="muted">Зареждане…</p>
{/if}
