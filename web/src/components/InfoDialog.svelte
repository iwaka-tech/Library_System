<script lang="ts">
  // Прозорче със заглавие и ✕. <dialog> сам пази фокуса, затваря се с Esc и
  // затъмнява фона - не ни трябва библиотека за модални прозорци.
  import type { Snippet } from 'svelte'

  let { title, children }: { title: string; children: Snippet } = $props()
  let dialog: HTMLDialogElement

  // Който го е сложил, го отваря и затваря през bind:this.
  export const open = () => dialog.showModal()
  export const close = () => dialog.close()
</script>

<!-- svelte-ignore a11y_click_events_have_key_events, a11y_no_noninteractive_element_interactions -->
<dialog class="info-dialog" bind:this={dialog} onclick={(e) => e.target === dialog && close()} aria-label={title}>
  <div class="sheet-head">
    <strong>{title}</strong>
    <button class="icon" onclick={close} aria-label="Затвори">✕</button>
  </div>
  <div class="info-body">{@render children()}</div>
</dialog>
