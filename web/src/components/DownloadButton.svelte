<script lang="ts">
  // „Изтегли“ -> колко е готово -> „Изтеглена“. Книгата отива в „Мои книги“.
  import { humanSize } from '../lib/api'
  import { myBooks } from '../lib/myBooks.svelte'
  import type { Edition } from '../lib/types'

  let { edition, showSize = false }: { edition: Edition; showSize?: boolean } = $props()
  const progress = $derived(myBooks.downloads[edition.id])
</script>

{#if progress}
  <button onclick={() => myBooks.cancel(edition.id)} title="Спри изтеглянето">↓ {progress.percent} % ✕</button>
{:else if myBooks.find(edition.id)}
  <a class="button" href="#/books" title="Чете се и без интернет">✓ Изтеглена</a>
{:else}
  <button onclick={() => myBooks.download(edition)} title={`За четене без интернет (${humanSize(edition.size)})`}>
    ↓ Изтегли{showSize ? ` (${humanSize(edition.size)})` : ''}
  </button>
{/if}
