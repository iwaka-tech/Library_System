<script lang="ts">
  // Отметките в книгата: отиди, бележка, махни. Част от NotesPanel.
  import type { Bookmark } from '../lib/types'

  let {
    bookmarks,
    page,
    onGoTo,
    onNote,
    onRemove,
  }: {
    bookmarks: Bookmark[]
    page: number
    onGoTo: (page: number) => void
    onNote: (position: string, note: string) => void
    onRemove: (position: string) => void
  } = $props()
</script>

{#if bookmarks.length === 0}
  <p class="muted">Още няма отметки. Отворете страница и натиснете „Отбележи“.</p>
{:else}
  <ul class="list">
    {#each bookmarks as b (b.position)}
      <li class="bookmark">
        <button class="goto" class:primary={Number(b.position) === page} onclick={() => onGoTo(Number(b.position))}>
          Стр. {b.position}
        </button>
        <input
          value={b.note}
          maxlength="300"
          placeholder="Бележка…"
          aria-label={`Бележка към страница ${b.position}`}
          onchange={(e) => onNote(b.position, e.currentTarget.value)}
        />
        <button class="icon" aria-label={`Махни отметката на страница ${b.position}`} onclick={() => onRemove(b.position)}>✕</button>
      </li>
    {/each}
  </ul>
{/if}
