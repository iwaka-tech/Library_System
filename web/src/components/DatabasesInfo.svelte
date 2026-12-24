<script lang="ts">
  // „Бази данни?“ - какво са базите: накратко, после по един ред за всяка и
  // накрая подробно. Абонаментните ги описва библиотекарят в своята програма,
  // свободните са вградени в сървъра и описанието им е тук.
  import type { Resource } from '../lib/types'
  import InfoDialog from './InfoDialog.svelte'

  let { resources }: { resources: Resource[] } = $props()
  let dialog = $state<InfoDialog>()

  const free = [
    { name: 'OpenAlex', url: 'https://openalex.org', text: 'Най-големият свободен каталог на научни публикации – във всички области и на всички езици.' },
    { name: 'PubMed', url: 'https://pubmed.ncbi.nlm.nih.gov', text: 'Медицина, ветеринарна медицина и биология – от Националната медицинска библиотека на САЩ.' },
  ]

  // Отваряме само http/https адреси (не "javascript:" и подобни).
  const safe = (url: string) => /^https?:\/\//i.test(url)
  const firstSentence = (text: string) => /^[^]*?[.!?](?=\s|$)/.exec(text.trim())?.[0] ?? text.trim()
</script>

{#if resources.length}
  <button class="chip" onclick={() => dialog?.open()}>Бази данни?</button>

  <InfoDialog title="Бази данни" bind:this={dialog}>
    <p>Това са търсачки за научни статии, книги и дисертации. За някои университетът плаща абонамент, други са свободни.</p>
    <ul class="list">
      {#each free as d (d.name)}
        <li>
          <a href={d.url} target="_blank" rel="noopener noreferrer"><strong>{d.name}</strong> ↗</a>
          <p class="muted small">{d.text}</p>
        </li>
      {/each}
      {#each resources as r (r.id)}
        <li>
          {#if safe(r.url)}
            <a href={r.url} target="_blank" rel="noopener noreferrer"><strong>{r.name}</strong> ↗</a>
          {:else}
            <strong>{r.name}</strong>
          {/if}
          {#if r.description}<p class="muted small">{firstSentence(r.description)}</p>{/if}
        </li>
      {/each}
    </ul>

    <h3>Как се ползват</h3>
    <p>
      Напишете темата в „Търсене“ – приложението пита включените бази едновременно и показва намереното заедно. Само в
      една търсите от филтъра „Къде да търся“. Базите със стрелка ↗ се отварят отделно, с вашата заявка.
    </p>
    <p>
      Търси сървърът на библиотеката, затова резултатите се виждат и от вкъщи. За самата база и за платена статия трябва
      вход – вижте „Как да вляза в базите?“.
    </p>
    {#each resources as r (r.id)}
      {#if r.description.trim() !== firstSentence(r.description)}
        <details>
          <summary>Повече за {r.name}</summary>
          <p class="long small">{r.description}</p>
        </details>
      {/if}
    {/each}
  </InfoDialog>
{/if}
