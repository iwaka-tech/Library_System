<script lang="ts">
  // Стъпките за вход от вкъщи в една база (текстът е в lib/accessGuides.ts).
  import type { AccessGuide } from '../lib/accessGuides'

  let { guide }: { guide: AccessGuide } = $props()
</script>

<a href={guide.url} target="_blank" rel="noopener noreferrer">{new URL(guide.url).host.replace('www.', '')} ↗</a>
<ol class="steps">
  {#each guide.steps as step (step)}<li>{step}</li>{/each}
</ol>
<p class="muted small">{guide.note}</p>
