<script lang="ts">
  // Прозорчето на „Резюме“. Едно е за цялото приложение (в App.svelte), а
  // бутоните до книгите само казват за коя книга да се отвори.
  import { modelName } from '../lib/aiText'
  import { aboutText } from '../lib/questionText'
  import { askPath, router } from '../lib/router.svelte'
  import { summaries } from '../lib/summaries.svelte'
  import AiConnect from './AiConnect.svelte'
  import InfoDialog from './InfoDialog.svelte'

  let dialog = $state<InfoDialog>()
  const book = $derived(summaries.book)
  const summary = $derived(summaries.result)

  $effect(() => {
    if (book) dialog?.open()
    else dialog?.close()
  })
  // Друг екран (напр. „Назад“ на телефона) - прозорчето се затваря.
  $effect(() => {
    void router.route
    return () => summaries.close()
  })
</script>

<InfoDialog title="Резюме" bind:this={dialog} onClose={() => summaries.close()}>
  {#if book}
    <div>
      <strong>{book.title}</strong>
      <p class="muted small">{book.author || 'Неизвестен автор'}{book.year ? ` · ${book.year}` : ''}</p>
    </div>
    {#if summaries.step === 'done' && summary}
      <p class="summary">{summary.text}</p>
      {#if summary.sources.length}
        <p class="muted small">
          По:
          {#each summary.sources as s, i (i)}
            {i ? ', ' : ''}{#if /^https?:\/\//.test(s.url)}<a href={s.url} target="_blank" rel="noopener noreferrer">{s.name} ↗</a>{:else}{s.name}{/if}{#if s.url.includes('.wikipedia.org/')}{' '}(CC BY-SA 4.0){/if}
          {/each}
        </p>
      {:else if !summary.shared}
        <p class="muted small">В интернет няма описание на книгата, затова е направено по първите ѝ страници.</p>
      {/if}
      <p class="muted small">
        Написано от ИИ{summary.model ? ` (${modelName(summary.model)})` : ''}, може да греши.
        <a href={`#${askPath(`Резюме: ${aboutText(book.title, book.author)}`.slice(0, 300))}`} onclick={() => dialog?.close()}>Кажете ни, ако не е вярно</a>.
      </p>
    {:else if summaries.step === 'login'}
      <AiConnect
        intro="За тази книга още няма резюме. Влезте безплатно в OpenRouter и ИИ ще го напише, а после ще го виждат всички."
        sent="Към ИИ се изпращат заглавието, авторът и намереното за книгата, а ако няма нищо – първите ѝ страници."
        returnTo={`#/book/${book.id}?summary`}
      />
    {:else if summaries.step === 'none'}
      <p>Не намерихме от какво да направим резюме.</p>
      <a href={`#${askPath(aboutText(book.title, book.author, book.year))}`} onclick={() => dialog?.close()}>💬 Питай библиотеката за тази книга</a>
    {:else if summaries.step === 'error'}
      <p class="error" role="alert">{summaries.error}</p>
      <button onclick={() => summaries.load()}>Опитай пак</button>
    {:else}
      <p class="muted" role="status">
        {summaries.step === 'web' ? 'Търсим какво пише за книгата в интернет…' : 'В интернет няма описание. Четем първите ѝ страници…'}
        <br />Първия път отнема до половин минута.
      </p>
    {/if}
  {/if}
</InfoDialog>
