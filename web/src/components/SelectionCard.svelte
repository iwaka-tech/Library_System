<script lang="ts">
  // Карта с действия за маркирания текст: превод, слушане, цитат, обяснение.
  // Компютър: до маркираното. Телефон: долу, над лентата с бутоните.
  import { onDestroy, untrack } from 'svelte'
  import { downloadStatus } from '../lib/aiFiles'
  import { isCyrillic } from '../lib/pageText'
  import { MAX_QUOTE } from '../lib/quotes'
  import { Speaker } from '../lib/speaker.svelte'
  import type { Picked } from '../lib/textLayer'
  import { loadTranslator, translate } from '../lib/translator'

  let {
    picked,
    canQuote,
    canExplain,
    onQuote,
    onExplain,
    onClose,
  }: {
    picked: Picked
    canQuote: boolean
    canExplain: boolean // без интернет ИИ го няма
    onQuote: () => void
    onExplain: () => void
    onClose: () => void
  } = $props()

  const MAX_EXPLAIN = 4000
  const bulgarian = $derived(isCyrillic([picked.text]))
  const speaker = new Speaker()
  let reading = $state<'original' | 'translation'>('original')
  let translation = $state('')
  let status = $state('')
  let error = $state('')
  let card = $state<HTMLDivElement>()
  let place = $state('')

  let run = 0
  async function showTranslation() {
    const now = ++run
    error = ''
    try {
      status = 'Зареждане на преводача…'
      await loadTranslator(downloadStatus('Сваляне на преводача', (s) => (status = s)))
      if (now !== run) return
      status = 'Превеждане…'
      const text = await translate(picked.text)
      if (now === run) translation = text
    } catch (e) {
      if (now === run) error = (e as Error).message
    } finally {
      if (now === run) status = ''
    }
  }

  function listen(which: 'original' | 'translation') {
    if (speaker.playing && reading !== which) speaker.stop()
    reading = which
    speaker.toggle(which === 'original' ? picked.text : translation)
  }

  // Ново маркиране - нова карта.
  $effect(() => {
    void picked
    untrack(() => {
      run++
      speaker.stop()
      translation = status = error = ''
    })
  })

  // Под маркираното, а ако няма място - над него. Мери се след всяка
  // промяна на съдържанието (преводът я прави по-висока).
  $effect(() => {
    void [translation, status, error, speaker.status, speaker.error]
    if (!card) return
    const { width, height } = card.getBoundingClientRect()
    const { left, top, bottom } = picked.rect
    const x = Math.min(Math.max(left, 8), window.innerWidth - width - 8)
    const below = bottom + 10
    const y = below + height < window.innerHeight - 8 ? below : Math.max(8, top - height - 10)
    place = `--x: ${x}px; --y: ${y}px`
  })

  onDestroy(() => {
    run++
    speaker.stop()
  })
</script>

<!-- preventDefault при натискане: иначе маркирането изчезва преди бутона. -->
<div class="selection-card" bind:this={card} style={place} role="dialog" aria-label="Маркиран текст" tabindex="-1"
  onmousedown={(e) => e.preventDefault()}>
  <div class="selection-actions">
    {#if !bulgarian}
      <button onclick={showTranslation} disabled={!!status}><span aria-hidden="true">🌐</span> Преведи</button>
    {/if}
    <button onclick={() => listen('original')} aria-pressed={speaker.playing && reading === 'original'}>
      <span aria-hidden="true">{speaker.playing && reading === 'original' ? '⏹' : '🎧'}</span>
      {speaker.playing && reading === 'original' ? 'Спри' : 'Слушай'}
    </button>
    {#if canQuote}
      <button onclick={onQuote} disabled={picked.text.length > MAX_QUOTE} title={picked.text.length > MAX_QUOTE ? `Цитатът е до ${MAX_QUOTE} знака` : ''}>
        <span aria-hidden="true">❝</span> Цитирай
      </button>
    {/if}
    {#if canExplain}
      <button onclick={onExplain} disabled={picked.text.length > MAX_EXPLAIN} title={picked.text.length > MAX_EXPLAIN ? `До ${MAX_EXPLAIN} знака наведнъж` : ''}>
        <span aria-hidden="true">✨</span> Обясни
      </button>
    {/if}
    <button class="icon" aria-label="Затвори" onclick={onClose}>✕</button>
  </div>
  {#if translation}
    <p class="selection-text" lang="bg">{translation}</p>
    <button class="link left small" onclick={() => listen('translation')}>
      {speaker.playing && reading === 'translation' ? '⏹ Спри' : '🎧 Слушай превода'}
    </button>
  {/if}
  {#if status || speaker.status}<p class="muted small" role="status">{status || speaker.status}</p>{/if}
  {#if error || speaker.error}<p class="error small" role="alert">{error || speaker.error}</p>{/if}
</div>
