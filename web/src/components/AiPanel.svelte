<script lang="ts">
  // Обяснение от ИИ: за маркирания откъс или за цялата страница.
  import { onDestroy, onMount, tick, untrack } from 'svelte'
  import { ai, askAi, type AiTask, type AiTurn } from '../lib/ai.svelte'
  import { modelName, noQuestionsText, quotaText } from '../lib/aiText'
  import { ApiError } from '../lib/api'
  import { Speaker } from '../lib/speaker.svelte'
  import AiConnect from './AiConnect.svelte'
  import LetterSize from './LetterSize.svelte'

  export interface Topic {
    page: number
    passage: string // празно = цялата страница
    start: number
    ask: boolean // веднага "Обясни" (натиснат е бутонът в картата)
  }

  let {
    edition,
    topic,
    getText,
    onResize,
    onSave,
    onClose,
  }: {
    edition: number
    topic: Topic
    getText: (page: number) => Promise<string[]>
    onResize: (steps: 1 | -1) => void
    onSave: ((answer: string, topic: Topic) => Promise<void>) | null // null = без бележки (библиотекар)
    onClose: () => void
  } = $props()

  const TASKS: { id: AiTask; label: string }[] = [
    { id: 'explain', label: 'Обясни' },
    { id: 'simpler', label: 'По-просто' },
    { id: 'example', label: 'Дай пример' },
    { id: 'summary', label: 'Обобщи' },
  ]

  let first = $state<{ task: AiTask; question: string } | null>(null) // с какво е започнал разговорът
  let turns = $state<AiTurn[]>([]) // след него: отговор, въпрос, отговор...
  let writing = $state(false)
  let error = $state('')
  let failed = $state(false) // последният въпрос е останал без (цял) отговор
  let question = $state('')
  let saved = $state(-1) // кой отговор е записан в бележките
  let body = $state<HTMLDivElement>()
  let abort: AbortController | null = null
  const speaker = new Speaker()
  let speaking = $state(-1)

  // Моделите понякога слагат Markdown, въпреки указанието.
  const plain = (text: string) => text.replace(/\*\*(.+?)\*\*/g, '$1').replace(/^#{1,6} /gm, '')

  function reset() {
    abort?.abort()
    speaker.stop()
    first = null
    turns = []
    error = ''
    failed = false
    saved = -1
    writing = false
  }

  // Зададеното (въпросът или бутоните) се качва до горния край на панела и
  // отговорът се чете отначало. Мястото отдолу расте, докато ИИ пише - затова
  // се повтаря при всяко парче, освен ако студентът сам не е превъртял.
  let scrolledTo = 0
  async function showAsked(force = false) {
    await tick()
    const asked = [...(body?.querySelectorAll('.chips, .asked') ?? [])].at(-1)
    if (!body || !asked) return
    // Стане ли текстът по-къс, браузърът сам връща панела - това не е студентът.
    const expected = Math.min(scrolledTo, body.scrollHeight - body.clientHeight)
    if (!force && Math.abs(body.scrollTop - expected) > 2) return
    const distance = asked.getBoundingClientRect().top - body.getBoundingClientRect().top - 8
    if (Math.abs(distance) > 1) body.scrollTop += distance
    scrolledTo = body.scrollTop
  }

  async function send() {
    if (!first) return
    const now = (abort = new AbortController())
    const history = turns.map(({ role, text }) => ({ role, text }))
    writing = true
    error = ''
    failed = false
    try {
      const pageText = (await getText(topic.page)).join('\n').slice(0, 8000)
      if (now.signal.aborted) return
      turns.push({ role: 'assistant', text: '' })
      const answer = turns[turns.length - 1]
      void showAsked(true)
      const write = (text: string) => {
        answer.text += text
        void showAsked()
      }
      answer.model = await askAi(edition, { ...first, passage: topic.passage, pageText, page: topic.page, turns: history }, write, now.signal)
    } catch (e) {
      if (now.signal.aborted) return
      if (turns.at(-1)?.role === 'assistant' && !turns.at(-1)?.text) turns.pop()
      const code = e instanceof ApiError ? e.code : ''
      if (code === 'ai_key') {
        ai.expired((e as Error).message) // показва се бутонът за вход
      } else {
        error = code === 'ai_quota' ? noQuestionsText() : (e as Error).message
        failed = code !== 'ai_quota' // при изчерпани въпроси нов опит не помага
        void showAsked(turns.at(-1)?.role !== 'assistant') // без отговор грешката е точно под въпроса
      }
    } finally {
      if (!now.signal.aborted) {
        writing = false
        void ai.loadQuota()
      }
    }
  }

  function start(task: AiTask, text = '') {
    reset()
    first = { task, question: text }
    void send()
  }

  function ask(event: SubmitEvent) {
    event.preventDefault()
    const text = question.trim()
    if (!text || writing) return
    question = ''
    if (!first || !turns.length) return start('question', text)
    // Недовършен отговор (грешка по средата) остава като част от разговора.
    // Въпрос, останал без отговор, се заменя: два поред не са разговор.
    if (turns.at(-1)?.role === 'user') turns.pop()
    turns.push({ role: 'user', text })
    void send()
  }

  // Същият въпрос отново: след грешка или за друг отговор - OpenRouter
  // избира модела наново.
  function retry() {
    speaker.stop()
    if (turns.at(-1)?.role === 'assistant') turns.pop()
    if (saved >= turns.length) saved = -1
    void send()
  }

  function stopWriting() {
    abort?.abort()
    writing = false
    if (!turns.at(-1)?.text) turns.pop()
    void ai.loadQuota()
  }

  async function save(i: number) {
    try {
      await onSave?.(plain(turns[i].text), topic)
      saved = i
    } catch (e) {
      error = (e as Error).message
    }
  }

  function listen(i: number) {
    if (speaking !== i) speaker.stop()
    speaking = i
    speaker.toggle(plain(turns[i].text))
  }

  // Нов откъс - нов разговор.
  $effect(() => {
    void topic
    untrack(() => {
      reset()
      if (topic.ask && ai.status?.connected) start('explain')
    })
  })
  // Връзката се проверява при първото отваряне; дотогава нищо не се пита.
  onMount(() => {
    if (ai.status) return void ai.loadQuota()
    void ai.load().then(() => {
      if (topic.ask && ai.status?.connected && !first) start('explain')
    })
  })
  onDestroy(() => {
    abort?.abort() // сървърът спира и заявката към OpenRouter
    speaker.stop()
  })
</script>

<aside class="side" aria-label="Обяснение от ИИ">
  <div class="side-head">
    <strong>Обяснение</strong>
    {#if ai.status?.connected}
      {#if ai.quota}<span class="muted small">{quotaText(ai.quota)}</span>{/if}
      <LetterSize {onResize} />
    {/if}
    <button class="icon" aria-label="Затвори" onclick={onClose}>✕</button>
  </div>

  <div class="side-body ai" bind:this={body}>
    <blockquote class="passage">
      {#if topic.passage}{topic.passage.length > 300 ? `${topic.passage.slice(0, 280).trimEnd()}…` : topic.passage}{:else}Цялата страница{/if}
      <span class="muted">стр. {topic.page}</span>
    </blockquote>

    {#if !ai.status?.connected}
      <AiConnect />
    {:else}
      <div class="chips">
        {#each TASKS as t (t.id)}
          <button class="chip" class:active={first?.task === t.id} onclick={() => start(t.id)}>{t.label}</button>
        {/each}
      </div>
      {#if first?.question}<p class="asked">{first.question}</p>{/if}
      {#each turns as turn, i (i)}
        {@const last = i === turns.length - 1}
        {#if turn.role === 'user'}
          <p class="asked">{turn.text}</p>
        {:else}
          {#if writing && last && !turn.text}<p class="muted" role="status">OpenRouter избира модел и чака отговора му…</p>{/if}
          <p class="answer" aria-live="polite">{plain(turn.text)}{#if writing && last}<span class="typing">▍</span>{/if}</p>
          {#if turn.text && !(writing && last)}
            <div class="actions small">
              <button class="link" onclick={() => listen(i)}>{speaker.playing && speaking === i ? '⏹ Спри' : '🎧 Слушай'}</button>
              {#if onSave}<button class="link" disabled={saved === i} onclick={() => save(i)}>{saved === i ? 'Записано в бележките' : '📝 Запази в бележките'}</button>{/if}
              {#if last && !error}<button class="link" onclick={retry}>🔄 Друг отговор</button>{/if}
            </div>
          {/if}
        {/if}
      {/each}
      {#if speaker.status}<p class="muted small" role="status">{speaker.status}</p>{/if}
      {#if error || speaker.error}
        <p class="error" role="alert">{error || speaker.error}</p>
        {#if error && failed}<button onclick={retry}>Опитай пак</button>{/if}
      {:else if ai.quota?.remaining === 0 && !writing}
        <p class="error">{noQuestionsText()}</p>
      {/if}
      {#if first && !writing}
        {@const model = turns.at(-1)?.model}
        <p class="muted small">{model ? `Отговори ${modelName(model)}. ` : ''}ИИ може да греши – проверявайте важното в книгата.</p>
      {/if}
    {/if}
  </div>

  {#if ai.status?.connected}
    <form class="ask" onsubmit={ask}>
      <input bind:value={question} maxlength="1000" placeholder={turns.length ? 'Попитайте още нещо…' : 'Ваш въпрос за текста…'} aria-label="Въпрос" />
      {#if writing}
        <button type="button" onclick={stopWriting}>Спри</button>
      {:else}
        <button class="primary" disabled={!question.trim()}>Питай</button>
      {/if}
    </form>
  {/if}
</aside>
