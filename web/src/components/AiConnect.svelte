<script lang="ts">
  // ИИ на студента: вход с OpenRouter, а после - колко въпроса остават.
  import { onMount } from 'svelte'
  import { ai } from '../lib/ai.svelte'
  import { noQuestionsText, quotaText } from '../lib/aiText'
  import { insideApp } from '../lib/browser'
  import OpenInBrowser from './OpenInBrowser.svelte'

  const inside = insideApp()
  let busy = $state(false)

  async function run(action: () => Promise<void>) {
    busy = true
    ai.error = ''
    try {
      await action()
    } catch (e) {
      ai.error = (e as Error).message
    } finally {
      busy = false
    }
  }

  onMount(() => {
    if (ai.status) void ai.loadQuota()
    else void ai.load()
  })
</script>

<div class="stack">
  {#if ai.error}<p class="error" role="alert">{ai.error}</p>{/if}
  {#if ai.status?.connected}
    <div class="card">
      <strong>Свързан с OpenRouter</strong>
      {#if ai.quota}<span>{ai.quota.remaining ? quotaText(ai.quota) : noQuestionsText()}</span>{/if}
      <button disabled={busy} onclick={() => run(() => ai.disconnect())}>Прекъсни връзката</button>
    </div>
  {:else if ai.status}
    <p>
      ИИ обяснява маркирания текст или цялата страница. Безплатно е – до 50 въпроса на ден. За всеки въпрос OpenRouter
      сам избира модела.
    </p>
    {#if inside}<OpenInBrowser service="OpenRouter" />{/if}
    <button class:primary={!inside} disabled={busy} onclick={() => run(() => ai.startLogin())}>
      {inside ? 'Опитай все пак оттук' : 'Вход с OpenRouter'}
    </button>
    <p class="muted small">
      На следващата страница изберете „Google“. Към ИИ се изпращат текстът на страницата и въпросът ви.
    </p>
  {:else if !ai.error}
    <p class="muted">Зареждане…</p>
  {/if}
</div>
