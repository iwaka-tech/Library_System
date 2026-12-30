<script lang="ts">
  // По-малък и по-голям шрифт - за текста на страницата, превода и обяснението.
  import { reading } from '../lib/reading.svelte'

  let { onResize }: { onResize: (steps: 1 | -1) => void } = $props()
</script>

<button class="icon" title="По-малък шрифт" aria-label="По-малък шрифт" disabled={reading.smallest} onclick={() => onResize(-1)}>А−</button>
<button class="icon" title="По-голям шрифт" aria-label="По-голям шрифт" disabled={reading.largest} onclick={() => onResize(1)}>А+</button>
