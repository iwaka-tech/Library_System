<script lang="ts">
  // Главният компонент: кой е влязъл и кой екран да се покаже.
  import { onMount } from 'svelte'
  import { ai } from './lib/ai.svelte'
  import { api, ApiError } from './lib/api'
  import { insideApp } from './lib/browser'
  import { questions } from './lib/questions.svelte'
  import { go, router } from './lib/router.svelte'
  import { flushSessions } from './lib/readingTracker'
  import { theme } from './lib/theme.svelte'
  import type { AuthConfig, Me } from './lib/types'
  import OutsideLinks from './components/OutsideLinks.svelte'
  import Account from './screens/Account.svelte'
  import Ask from './screens/Ask.svelte'
  import Book from './screens/Book.svelte'
  import Catalog from './screens/Catalog.svelte'
  import Login from './screens/Login.svelte'
  import Profile from './screens/Profile.svelte'
  import Search from './screens/Search.svelte'

  let me = $state<Me | null>(null)
  let checking = $state(true)
  let offline = $state(false)
  let fakeAi = $state(false)

  onMount(async () => {
    api.get<AuthConfig>('/auth/config').then((c) => (fakeAi = c.fakeAi)).catch(() => {})
    try {
      me = await api.get<Me>('/me')
      await ai.finishLogin() // връщане от входа в OpenRouter
      void flushSessions() // ако има сесии четене, записани без интернет
    } catch (e) {
      offline = e instanceof ApiError && e.code === 'offline'
    } finally {
      checking = false
    }
  })

  // Има ли нов отговор от библиотеката: пита се при вход, при всяко връщане
  // в приложението и на 5 минути. Без връзка просто остава старото число.
  const student = $derived(!!me?.profileComplete && me.role === 'student')
  function checkAnswers() {
    if (student && document.visibilityState === 'visible') questions.load().catch(() => {})
  }
  $effect(() => {
    checkAnswers()
    const timer = setInterval(checkAnswers, 5 * 60_000)
    return () => clearInterval(timer)
  })

  const titles: Record<string, string> = {
    catalog: 'Каталог',
    book: 'Издание',
    search: 'Търсене навсякъде',
    ask: 'Питай библиотеката',
    account: 'Профил',
  }
</script>

<svelte:document onvisibilitychange={checkAnswers} />

{#if fakeAi}
  <p class="test-bar">Пробен сървър: входът в OpenRouter и отговорите на ИИ тук са измислени.</p>
{/if}
{#if insideApp()}<OutsideLinks />{/if}
{#if checking}
  <p class="center muted">Зареждане…</p>
{:else if offline && !me}
  <p class="center error">Няма връзка със сървъра.</p>
{:else if !me}
  <Login onLogin={(m) => (me = m)} />
{:else if !me.profileComplete}
  <main class="page narrow"><Profile firstTime={true} onSaved={(m) => (me = m)} /></main>
{:else if router.route.name === 'read'}
  <!-- Четецът (с pdf.js, ~1.7 MB) се зарежда чак когато потрябва. -->
  {#await import('./screens/Reader.svelte')}
    <p class="center muted">Отваряне на четеца…</p>
  {:then { default: Reader }}
    {#key router.route.id}<Reader id={router.route.id} {me} />{/key}
  {/await}
{:else}
  <!-- Рамка: на телефон - заглавие горе и раздели долу (палецът стига);
       на компютър - раздели в колона вляво и широко съдържание (app.css). -->
  <div class="shell">
  <header class="topbar">
    {#if router.route.name === 'book'}
      <button class="icon" aria-label="Назад" onclick={() => history.back()}>←</button>
    {/if}
    <h1>{titles[router.route.name]}</h1>
    <button class="icon" aria-label={theme.dark ? 'Светла тема' : 'Тъмна тема'} title={theme.dark ? 'Светла тема' : 'Тъмна тема'}
      onclick={() => theme.toggle()}>{theme.dark ? '☀️' : '🌙'}</button>
  </header>
  <main class="page" class:wide={router.route.name === 'search' || router.route.name === 'catalog'}>
    {#if router.route.name === 'book'}
      {#key router.route.id}<Book id={router.route.id} />{/key}
    {:else if router.route.name === 'search'}
      <Search q={router.route.q} filters={router.route.filters} />
    {:else if router.route.name === 'ask' && student}
      <Ask about={router.route.about} />
    {:else if router.route.name === 'account'}
      <Account {me} onLogout={() => { me = null; ai.forget(); questions.forget(); go('/') }} onChanged={(m) => (me = m)} />
    {:else}
      <Catalog />
    {/if}
  </main>
  <nav class="tabs" aria-label="Раздели">
    <span class="brand"><img src="/favicon.svg" alt="" width="32" height="32" /> Библиотека ТрУ</span>
    <a href="#/" class:active={router.route.name === 'catalog' || router.route.name === 'book'}>📚<span>Каталог</span></a>
    <a href="#/search" class:active={router.route.name === 'search'}>🔎<span>Търсене</span></a>
    {#if student}
      <a href="#/ask" class:active={router.route.name === 'ask'}>
        💬<span>Питай</span>
        {#if questions.unread}<b class="badge" aria-label={`Нови отговори: ${questions.unread}`}>{questions.unread}</b>{/if}
      </a>
    {/if}
    <a href="#/account" class:active={router.route.name === 'account'}>👤<span>Профил</span></a>
  </nav>
  </div>
{/if}
