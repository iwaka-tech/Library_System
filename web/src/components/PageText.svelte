<script lang="ts">
  // Страницата като текст с избран размер на шрифта. Кое е абзац и кое
  // картинка (схема, таблица, формула) решава lib/pageFlow.ts.
  import { isCyrillic } from '../lib/pageText'
  import type { PageView } from '../lib/pageView'

  let { view, waiting, box = $bindable() }: { view: PageView; waiting: boolean; box?: HTMLElement } = $props()

  let enlarged = $state<number[]>([]) // кои картинки са уголемени
  $effect.pre(() => {
    void view
    enlarged = []
  })
  const toggle = (i: number) => (enlarged = enlarged.includes(i) ? enlarged.filter((n) => n !== i) : [...enlarged, i])
  const onlyPicture = $derived(view.blocks.length > 0 && view.blocks.every((b) => b.kind === 'picture'))
  // Заглавието е по-едро от текста, но дълга дума трябва да се събере на телефон.
  const fontSize = (scale: number) => (scale > 1 ? `max(1em, min(${scale}em, 2.6rem))` : null)
</script>

{#if !view.blocks.length}
  <p class="muted flow-note">Тази страница е празна.</p>
{:else if onlyPicture}
  <p class="muted flow-note">На тази страница няма текст, само изображение. Натиснете го, за да се уголеми.</p>
{:else if view.scanned}
  <p class="muted flow-note">Страницата е снимана, а текстът е разпознат от компютър. Може да има грешки.</p>
{/if}
<article class="flow" class:waiting bind:this={box} aria-label="Страница {view.page}">
  {#each view.blocks as b, i (b)}
    {#if b.kind === 'picture'}
      {@const large = enlarged.includes(i)}
      <!-- Широка таблица се побира дребна; уголемена се плъзга настрани. -->
      <div class="picture" class:large data-y={b.box.y0} style:--width="{((b.box.x1 - b.box.x0) / b.size).toFixed(2)}em"
        role="button" tabindex="0" aria-pressed={large} aria-label="Уголеми изображението"
        onclick={() => toggle(i)}
        onkeydown={(e) => { if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); toggle(i) } }}
        {@attach (node) => node.append(b.canvas)}></div>
    {:else}
      <!-- Всичко е на един ред: нов ред тук би се видял и на екрана (pre-line). -->
      <svelte:element this={b.heading ? 'h3' : 'p'} class:item={b.item} data-at={b.at} data-y={b.y} lang={isCyrillic(b.runs.map((r) => r.text)) ? 'bg' : 'en'} style:font-size={fontSize(b.scale)}>{#each b.runs as r}<svelte:element this={r.rise ?? 'span'} class:bold={r.bold} class:italic={r.italic} class:mono={r.mono}>{r.text}</svelte:element>{/each}</svelte:element>
    {/if}
  {/each}
</article>
