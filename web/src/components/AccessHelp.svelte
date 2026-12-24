<script lang="ts">
  // „Как да вляза в базите?“ - кратко ръководство за абонаментните бази.
  import { accessGuides } from '../lib/accessGuides'
  import type { Resource } from '../lib/types'
  import AccessSteps from './AccessSteps.svelte'
  import InfoDialog from './InfoDialog.svelte'

  let { resources }: { resources: Resource[] } = $props()
  let dialog = $state<InfoDialog>()

  // Само за базите, които библиотеката показва.
  const guides = $derived(
    Object.entries(accessGuides).flatMap(([key, guide]) => (guide && resources.some((r) => r.live === key) ? [guide] : [])),
  )
</script>

{#if guides.length}
  <button class="chip" onclick={() => dialog?.open()}>Как да вляза в базите?</button>

  <InfoDialog title="Как да вляза в базите" bind:this={dialog}>
    <p>Търсенето в приложението не иска отделен вход. Вход трябва, когато отваряте самата база или платена статия.</p>
    <p><strong>От университета:</strong> свържете се с неговата мрежа и отворете базата. Парола не трябва.</p>
    <p><strong>От вкъщи:</strong> подгответе достъпа веднъж за всяка база.</p>
    {#each guides as g (g.title)}
      <section class="access">
        <h3>{g.title}</h3>
        <AccessSteps guide={g} />
      </section>
    {/each}
    <p class="muted small">
      Паролите за базите са отделни – не ползвайте тази от университетския си имейл. OpenAlex и PubMed са свободни и вход
      не трябва. Ако нещо не се получи, <a href="#/ask">питайте библиотеката</a>.
    </p>
  </InfoDialog>
{/if}
