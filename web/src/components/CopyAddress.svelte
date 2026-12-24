<script lang="ts">
  // Адрес с бутон „Копирай“ - за отваряне в друг браузър.
  let { address }: { address: string } = $props()
  let copied = $state(false)

  async function copy() {
    // Без разрешение за клипборда адресът пак се вижда и може да се маркира.
    // По http (телефон в домашната мрежа) браузърът изобщо няма clipboard.
    const done = navigator.clipboard?.writeText(address).then(
      () => true,
      () => false,
    )
    copied = (await done) ?? false
  }
</script>

<div class="copy">
  <code>{address}</code>
  <button onclick={copy}>{copied ? 'Копирано' : 'Копирай'}</button>
</div>
