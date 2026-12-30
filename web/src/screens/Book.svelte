<script lang="ts">
  import { onMount, tick } from 'svelte'
  import { api, humanSize } from '../lib/api'
  import { myBooks } from '../lib/myBooks.svelte'
  import { aboutText } from '../lib/questionText'
  import { askPath, go, replace } from '../lib/router.svelte'
  import { summaries } from '../lib/summaries.svelte'
  import type { Edition } from '../lib/types'
  import DownloadButton from '../components/DownloadButton.svelte'
  import Origin from '../components/Origin.svelte'

  let { id, summary }: { id: number; summary: boolean } = $props() // summary = направо на резюмето
  let edition = $state<Edition | null>(null)
  let error = $state('')
  const position = $derived(myBooks.find(id)?.position || edition?.progress)

  onMount(async () => {
    try {
      edition = await api.get<Edition>(`/editions/${id}`)
    } catch (e) {
      edition = myBooks.find(id)?.edition ?? null // изтеглената се вижда и без интернет
      if (!edition) error = (e as Error).message
    }
    if (summary && edition) {
      replace(`/book/${id}`) // при връщане назад да не се отваря пак
      await tick() // смяната на адреса затваря прозорчето - затова се отваря след нея
      summaries.show(edition)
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
      <Origin ours={true} />
    </div>

    <div class="book-actions">
      {#if edition.readable}
        <button class="primary" onclick={() => go(`/read/${edition!.id}`)}>
          {position ? `Продължи от стр. ${position}` : 'Чети'}
        </button>
        <DownloadButton {edition} showSize={true} />
      {/if}
      <button onclick={() => summaries.show(edition!)}>✨ Резюме</button>
    </div>
    {#if myBooks.errors[id]}<p class="error" role="alert">{myBooks.errors[id]}</p>{/if}
    {#if !edition.readable}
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
