<script lang="ts">
  // Един въпрос към библиотеката с отговорите му.
  import { questions } from '../lib/questions.svelte'
  import { dateBg, splitLinks } from '../lib/questionText'
  import type { Question } from '../lib/types'

  let { question, fresh }: { question: Question; fresh: boolean } = $props()

  let writing = $state(false)
  let text = $state('')
  let busy = $state(false)
  let error = $state('')

  async function run(action: () => Promise<void>) {
    busy = true
    error = ''
    try {
      await action()
    } catch (e) {
      error = (e as Error).message
    } finally {
      busy = false
    }
  }

  function send(event: SubmitEvent) {
    event.preventDefault()
    void run(async () => {
      await questions.write(question.id, text)
      text = ''
      writing = false
    })
  }

  function remove() {
    if (confirm('Въпросът и отговорите му ще бъдат изтрити и при библиотеката. Продължавате ли?'))
      void run(() => questions.remove(question.id))
  }
</script>

<article class="card question">
  <div class="question-head">
    <strong>{question.about || 'Въпрос'}</strong>
    <!-- Последната дума е на студента (дописал е нещо) - значи пак се чака. -->
    {#if fresh && question.messages.at(-1)?.fromLibrary}
      <span class="tag oa">Нов отговор</span>
    {:else if question.waiting}
      <span class="tag">Чака отговор</span>
    {/if}
  </div>
  {#each question.messages as m (m.id)}
    <div class={m.fromLibrary ? 'reply' : 'asked'}>
      <span class="muted small">
        {m.fromLibrary ? 'Библиотека на Тракийския университет' : question.anonymous ? 'Вие, анонимно' : 'Вие'} · {dateBg(m.date)}
      </span>
      <!-- Адресите в отговора на библиотеката стават връзки. -->
      <p class="answer">{#each m.fromLibrary ? splitLinks(m.text) : [{ text: m.text }] as part}{#if 'url' in part}<a href={part.url} target="_blank" rel="noopener noreferrer">{part.text}</a>{:else}{part.text}{/if}{/each}</p>
    </div>
  {/each}

  {#if writing}
    <form class="stack" onsubmit={send}>
      <!-- svelte-ignore a11y_autofocus -->
      <textarea bind:value={text} autofocus required maxlength="4000" rows="3" aria-label="Съобщение до библиотеката"></textarea>
      <div class="actions">
        <button class="primary" disabled={busy || !text.trim()}>Изпрати</button>
        <button type="button" class="link" onclick={() => (writing = false)}>Отказ</button>
      </div>
    </form>
  {:else}
    <div class="actions small">
      <button class="link" onclick={() => (writing = true)}>{question.waiting ? 'Добави още нещо' : 'Напиши отговор'}</button>
      <button class="link" disabled={busy} onclick={remove}>Изтрий</button>
    </div>
  {/if}
  {#if error}<p class="error" role="alert">{error}</p>{/if}
</article>
