<script lang="ts">
  // Приложението е отворено вътре в друга програма, а оттам входът обикновено
  // не минава (вж. lib/browser.ts). Казва какво да се направи.
  import CopyAddress from './CopyAddress.svelte'

  let { service }: { service: string } = $props()
</script>

<div class="card notice">
  <strong>Оттук входът няма да мине</strong>
  <p class="small">
    Библиотеката е отворена вътре в друга програма, а {service} пуска само от истински браузър. Отворете този адрес в
    Chrome, Edge, Firefox или Safari:
  </p>
  <CopyAddress address={location.origin} />
</div>
