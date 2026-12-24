<script lang="ts">
  // Връзките навън, когато библиотеката е отворена вътре в друга програма
  // (вж. lib/browser.ts). Издателите и базите често проверяват дали отсреща
  // има човек, а в такъв прозорец проверката се върти без край. Затова първо
  // даваме адреса за истински браузър, а който иска - опитва и оттук.
  import CopyAddress from './CopyAddress.svelte'
  import InfoDialog from './InfoDialog.svelte'

  let dialog = $state<InfoDialog>()
  let address = $state('')
  let link: HTMLAnchorElement | undefined
  let trying = false // „Опитай все пак“ натиска същата връзка още веднъж

  // Един обработчик за целия документ стига за всички екрани. Фазата capture
  // е преди обработчика на самата връзка: спряното натискане не прави нищо,
  // вместо да копира търсенето и чак тогава да спре.
  function onclickcapture(e: MouseEvent) {
    const a = (e.target as Element).closest<HTMLAnchorElement>('a[target="_blank"]')
    if (!a || trying) return
    e.preventDefault()
    e.stopPropagation()
    link = a
    // data-reopen: бутонът прави и друго, освен да отвори адрес. Затова в
    // браузъра се отваря библиотеката на същото място, а не самият сайт.
    address = 'reopen' in a.dataset ? location.href : a.href
    dialog?.open()
  }

  function tryHere() {
    dialog?.close()
    trying = true
    link?.click()
    trying = false
  }
</script>

<svelte:document {onclickcapture} />

<InfoDialog title="Оттук сайтът може да не се отвори" bind:this={dialog}>
  <p>
    Библиотеката е отворена вътре в друга програма. Оттам много сайтове спират на „Are you a robot?“ и проверката не
    минава. Отворете този адрес в Chrome, Edge, Firefox или Safari:
  </p>
  {#key address}<CopyAddress {address} />{/key}
  <button onclick={tryHere}>Опитай все пак оттук</button>
</InfoDialog>
