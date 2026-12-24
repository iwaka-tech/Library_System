<script lang="ts">
  // „Питай библиотеката“. Отговаря библиотекарят от своята програма, а
  // студентът избира за всеки въпрос: с името си или анонимно.
  import { onMount, untrack } from 'svelte'
  import { questions } from '../lib/questions.svelte'
  import { go } from '../lib/router.svelte'
  import QuestionCard from '../components/QuestionCard.svelte'

  let { about }: { about: string } = $props() // за коя книга или статия е

  let error = $state('')
  let busy = $state(false)
  let sent = $state(false)
  let writing = $state(!!questions.text) // има започната чернова
  let fresh = $state<number[]>([]) // отговорите, които вижда за пръв път

  const me = $derived(questions.identity)
  const signature = $derived(me ? [me.name, me.faculty].filter(Boolean).join(', ') : '')
  // Последно променените отгоре - там е и новият отговор.
  const list = $derived([...questions.list].sort((a, b) => b.messages.at(-1)!.id - a.messages.at(-1)!.id))
  const formOpen = $derived(writing || !!about || (!list.length && !sent))

  onMount(() => {
    questions.load().catch((e: Error) => (error = e.message))
  })

  // Каквото е на екрана, е видяно - и ако отговорът дойде, докато е отворен.
  $effect(() => {
    const unread = questions.list.filter((q) => q.unread)
    untrack(() => {
      for (const q of unread) {
        fresh.push(q.id)
        void questions.seen(q)
      }
    })
  })

  async function send(event: SubmitEvent) {
    event.preventDefault()
    busy = true
    error = ''
    try {
      await questions.ask(about)
      sent = true
      writing = false
      if (about) go('/ask')
    } catch (e) {
      error = (e as Error).message
    } finally {
      busy = false
    }
  }
</script>

<div class="stack">
  {#if !me}
    {#if !error}<p class="muted">Зареждане…</p>{/if}
  {:else if formOpen}
    <form class="card question" onsubmit={send}>
      {#if about}
        <div class="about">
          <span><span class="muted">Относно:</span> {about}</span>
          <button type="button" class="icon" aria-label="Махни „Относно“" onclick={() => { writing = true; go('/ask') }}>✕</button>
        </div>
      {/if}
      <label class="field">
        <span>Вашият въпрос</span>
        <textarea bind:value={questions.text} required maxlength="4000" rows="5"
          placeholder="Например: търся учебник, не намирам статия, трябва ми помощ с базите…"></textarea>
      </label>
      <fieldset class="signature">
        <legend>Как да изпратим въпроса?</legend>
        <label>
          <input type="radio" name="signature" bind:group={questions.anonymous} value={false} />
          <span><strong>С име</strong><br /><span class="muted small">Библиотеката ще види: {signature}</span></span>
        </label>
        <label>
          <input type="radio" name="signature" bind:group={questions.anonymous} value={true} />
          <span>
            <strong>Анонимно</strong><br />
            <span class="muted small">
              Не записваме кой пита. Отговорът ще се вижда само на това устройство, докато не излезете от профила си.
            </span>
          </span>
        </label>
      </fieldset>
      <button class="primary" disabled={busy || !questions.text.trim()}>
        {questions.anonymous ? 'Изпрати анонимно' : 'Изпрати с името ми'}
      </button>
    </form>
  {:else}
    {#if sent}<p class="ok" role="status">Въпросът е изпратен. Отговорът ще се появи тук.</p>{/if}
    <button class="primary" onclick={() => { writing = true; sent = false }}>+ Нов въпрос</button>
  {/if}
  {#if error}<p class="error" role="alert">{error}</p>{/if}

  {#if me && list.length}
    <h3>Вашите въпроси</h3>
    {#each list as q (q.id)}
      <QuestionCard question={q} fresh={fresh.includes(q.id)} />
    {/each}
  {/if}
</div>
