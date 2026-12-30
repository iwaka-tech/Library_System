<script lang="ts">
  // Откъде е намереното: от нашата библиотека (знакът на приложението) или от
  // друга база (глобус). С думи се показва при задържане на курсора, а на
  // телефон - при докосване.
  let { ours }: { ours: boolean } = $props()
  const text = $derived(ours ? 'Нашата библиотека' : 'Други бази')
</script>

<span class="origin" role="img" aria-label={text} data-tip={text} tabindex="-1">
  {#if ours}<img src="/favicon.svg" alt="" width="20" height="20" />{:else}<span aria-hidden="true">🌐</span>{/if}
</span>
