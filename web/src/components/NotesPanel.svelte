<script lang="ts">
  // "Моите бележки" към книгата: бележки с цитати и отметките.
  import { onDestroy, tick } from 'svelte'
  import type { Notes } from '../lib/notes.svelte'
  import { noteAsText, splitBody, type Note, type NoteQuote, type Source } from '../lib/quotes'
  import type { Bookmark } from '../lib/types'
  import BookmarkList from './BookmarkList.svelte'

  let {
    notes,
    source,
    bookmarks,
    page,
    tab = $bindable(),
    onShowQuote,
    onGoTo,
    onNote,
    onRemove,
    onClose,
  }: {
    notes: Notes
    source: Source
    bookmarks: Bookmark[]
    page: number
    tab: 'notes' | 'marks'
    onShowQuote: (quote: NoteQuote) => void
    onGoTo: (page: number) => void
    onNote: (position: string, note: string) => void
    onRemove: (position: string) => void
    onClose: () => void
  } = $props()

  let editor = $state<HTMLTextAreaElement>()
  let copied = $state(0)
  const draft = $derived(notes.draft)
  // Най-новата отгоре; отворената за писане е в полето, не в списъка.
  const shown = $derived(notes.list.filter((n) => n.id !== draft?.id).reverse())

  async function edit(note?: Note) {
    await notes.edit(note)
    await tick()
    editor?.focus()
  }

  function remove(note: Note) {
    if (confirm('Бележката ще бъде изтрита. Продължавате ли?')) void notes.remove(note.id)
  }

  async function copy(note: Note) {
    await navigator.clipboard.writeText(noteAsText(note, source))
    copied = note.id
    setTimeout(() => (copied = 0), 2000)
  }

  // След "Цитирай" се пише направо след препратката. На телефон не: там
  // клавиатурата би закрила книгата.
  let quoteCount = 0
  $effect(() => {
    const count = draft?.quotes.length ?? 0
    if (count > quoteCount && matchMedia('(hover: hover)').matches)
      void tick().then(() => {
        editor?.focus()
        editor?.setSelectionRange(notes.cursor, notes.cursor)
      })
    quoteCount = count
  })

  const rememberCursor = () => (notes.cursor = editor?.selectionStart ?? notes.cursor)
  const short = (text: string) => (text.length > 220 ? `${text.slice(0, 200).trimEnd()}…` : text)

  onDestroy(() => void notes.save())
</script>

{#snippet quoteList(quotes: NoteQuote[], editing: boolean)}
  {#each quotes as q (q.number)}
    <div class="quote">
      <button class="quote-link" onclick={() => onShowQuote(q)} title="Покажи в книгата">
        <strong>[{q.number}]</strong> „{short(q.text)}“ <span class="muted">стр. {q.position}</span>
      </button>
      {#if editing}
        <button class="icon" aria-label={`Махни цитат ${q.number}`} onclick={() => notes.removeQuote(q.number)}>✕</button>
      {/if}
    </div>
  {/each}
{/snippet}

<aside class="side" aria-label="Моите бележки">
  <div class="side-head">
    <div class="segments" role="tablist">
      <button role="tab" aria-selected={tab === 'notes'} onclick={() => (tab = 'notes')}>Бележки ({notes.list.length})</button>
      <button role="tab" aria-selected={tab === 'marks'} onclick={() => (tab = 'marks')}>Отметки ({bookmarks.length})</button>
    </div>
    <button class="icon" aria-label="Затвори" onclick={onClose}>✕</button>
  </div>
  <div class="side-body">
    {#if tab === 'marks'}
      <BookmarkList {bookmarks} {page} {onGoTo} {onNote} {onRemove} />
    {:else}
      {#if notes.error}<p class="error" role="alert">{notes.error}</p>{/if}

      {#if draft}
        <div class="note editing">
          <textarea bind:this={editor} bind:value={draft.body} maxlength="20000" rows="4" aria-label="Текст на бележката"
            placeholder="Вашата бележка… Маркирайте текст в книгата и натиснете „Цитирай“ – тук ще се появи препратка към него."
            oninput={() => { rememberCursor(); notes.changed() }} onkeyup={rememberCursor} onpointerup={rememberCursor}></textarea>
          {@render quoteList(draft.quotes, true)}
          <div class="actions">
            <button class="primary" onclick={() => notes.finish()}>Готово</button>
            <span class="muted small" role="status">
              {notes.saving ? 'Записване…' : draft.id && !notes.dirty ? 'Записано' : 'Записва се само'}
            </span>
          </div>
        </div>
      {:else}
        <button class="primary" onclick={() => edit()}>+ Нова бележка</button>
      {/if}

      {#each shown as note (note.id)}
        <article class="note">
          {#if note.body.trim()}
            <p class="note-body">{#each splitBody(note.body, note.quotes) as part}{#if 'quote' in part}<button class="marker" title={part.quote.text} aria-label={`Цитат ${part.quote.number}, страница ${part.quote.position}`} onclick={() => onShowQuote(part.quote)}>[{part.quote.number}]</button>{:else}{part.text}{/if}{/each}</p>
          {/if}
          {@render quoteList(note.quotes, false)}
          <div class="actions small">
            <button class="link" onclick={() => edit(note)}>Промени</button>
            <button class="link" onclick={() => copy(note)}>{copied === note.id ? 'Копирано' : 'Копирай с източниците'}</button>
            <button class="link" onclick={() => remove(note)}>Изтрий</button>
          </div>
        </article>
      {/each}

      {#if !draft && !notes.list.length}
        <p class="muted">Още няма бележки към тази книга. Напишете своя или маркирайте текст в страницата и натиснете „Цитирай“.</p>
      {/if}
    {/if}
  </div>
</aside>
