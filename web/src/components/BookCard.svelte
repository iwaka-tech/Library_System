<script lang="ts">
  // Книга от нашата библиотека - в „Търсене“ и в „Мои книги“.
  import type { Snippet } from 'svelte'
  import { go } from '../lib/router.svelte'
  import { myBooks } from '../lib/myBooks.svelte'
  import { summaries } from '../lib/summaries.svelte'
  import type { Edition } from '../lib/types'
  import DownloadButton from './DownloadButton.svelte'
  import Origin from './Origin.svelte'

  let { edition: e, progress, actions }: {
    edition: Edition
    progress?: Snippet // „стр. 12 от 240“ - в „Мои книги“
    actions?: Snippet // още бутони, вместо „Изтегли“
  } = $props()
  const started = $derived(Number(myBooks.find(e.id)?.position) > 1)
</script>

<div class="card book">
  <a class="book-head" href={`#/book/${e.id}`}>
    <span class="cover" data-format={e.format}>{e.formatName}</span>
    <span class="info">
      <strong>{e.title}</strong>
      <span class="muted">{e.author || 'Неизвестен автор'}{e.year ? ` · ${e.year}` : ''}</span>
      {#if e.category}<span class="tag">{e.category}</span>{/if}
    </span>
  </a>
  {#if !progress}<Origin ours={true} />{/if}
  {@render progress?.()}
  <div class="book-actions">
    {#if e.readable}
      <button class="primary" onclick={() => go(`/read/${e.id}`)}>{started ? 'Продължи' : 'Чети'}</button>
    {/if}
    {#if e.readable && !actions}<DownloadButton edition={e} />{/if}
    <button onclick={() => summaries.show(e)}>✨ Резюме</button>
    {@render actions?.()}
  </div>
  {#if myBooks.errors[e.id]}<p class="error small" role="alert">{myBooks.errors[e.id]}</p>{/if}
</div>
