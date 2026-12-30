<script lang="ts">
  // Профилът на студента. Полетата ги задава библиотекарят в своята
  // програма ("Студенти" -> "Полета на профила…") - тук формата се строи
  // по тях. Проверките са на сървъра (същите като в настолната програма).
  import { onMount } from 'svelte'
  import { api } from '../lib/api'
  import type { Me, ProfileField } from '../lib/types'

  let { firstTime, onSaved }: { firstTime: boolean; onSaved: (me: Me) => void } = $props()

  let fields = $state<ProfileField[]>([])
  let values = $state<Record<string, string>>({})
  let error = $state('')
  let saved = $state(false)
  let busy = $state(false)
  const today = new Date().toISOString().slice(0, 10)

  async function load() {
    error = ''
    try {
      fields = await api.get<ProfileField[]>('/profile-fields')
      const current = await api.get<{ values: Record<string, string> }>('/me/profile')
      values = Object.fromEntries(fields.map((f) => [String(f.id), current.values[String(f.id)] ?? '']))
    } catch (e) {
      error = (e as Error).message
    }
  }
  onMount(load)

  async function save(event: SubmitEvent) {
    event.preventDefault()
    busy = true
    error = ''
    saved = false
    try {
      const me = await api.put<Me>('/me/profile', { values })
      saved = true
      onSaved(me)
    } catch (e) {
      error = (e as Error).message
    } finally {
      busy = false
    }
  }
</script>

<form class="stack" onsubmit={save}>
  {#if firstTime}
    <h2>Добре дошли!</h2>
    <p class="muted">Преди да започнете, попълнете профила си. Полетата със * са задължителни.</p>
  {/if}
  {#each fields as f (f.id)}
    <label class="field">
      <span>{f.label}{#if f.required} *{:else} <span class="muted">(по желание)</span>{/if}</span>
      {#if f.kind === 'choice'}
        <select bind:value={values[String(f.id)]} required={f.required}>
          <option value="">— изберете —</option>
          {#each f.options as o}<option value={o}>{o}</option>{/each}
        </select>
      {:else if f.kind === 'date'}
        <input type="date" min="1900-01-01" max={today} bind:value={values[String(f.id)]} required={f.required} />
      {:else if f.kind === 'number'}
        <input inputmode="numeric" pattern="[0-9]*" maxlength="200" bind:value={values[String(f.id)]} required={f.required} />
      {:else if f.kind === 'phone'}
        <input type="tel" placeholder="напр. 0888 123 456" bind:value={values[String(f.id)]} required={f.required} />
      {:else}
        <input maxlength="200" bind:value={values[String(f.id)]} required={f.required} />
      {/if}
    </label>
  {/each}
  {#if error}<p class="error" role="alert">{error}</p>{/if}
  {#if saved && !firstTime}<p class="ok">Профилът е запазен.</p>{/if}
  {#if error && fields.length === 0}
    <button type="button" class="primary" onclick={load}>Опитай пак</button>
  {:else}
    <button class="primary" disabled={busy || fields.length === 0}>{firstTime ? 'Продължи' : 'Запази'}</button>
  {/if}
</form>
