<script lang="ts">
  // Главният компонент: кой е влязъл и кой екран да се покаже.
  import { onMount } from 'svelte'
  import { ai } from './lib/ai.svelte'
  import { api, ApiError } from './lib/api'
  import { insideApp } from './lib/browser'
  import { connection, noConnection } from './lib/connection.svelte'
  import { myBooks } from './lib/myBooks.svelte'
  import { questions } from './lib/questions.svelte'
  import { replace, router } from './lib/router.svelte'
  import { flushSessions } from './lib/readingTracker'
  import { summaries } from './lib/summaries.svelte'
  import { theme } from './lib/theme.svelte'
  import type { AuthConfig, Me } from './lib/types'
  import OutsideLinks from './components/OutsideLinks.svelte'
  import SummaryDialog from './components/SummaryDialog.svelte'
  import Account from './screens/Account.svelte'
  import Ask from './screens/Ask.svelte'
  import Book from './screens/Book.svelte'
  import Login from './screens/Login.svelte'
  import MyBooks from './screens/MyBooks.svelte'
  import Profile from './screens/Profile.svelte'
  import Search from './screens/Search.svelte'

  let me = $state<Me | null>(null)
  let checking = $state(true)
  let fakeAi = $state(false)

  // Кой е влязъл последно на това устройство. Без интернет сървърът не може да
  // каже, а изтеглените книги са негови (и водният знак е с имейла му).
  const ME = 'library.me'
  function savedMe(): Me | null {
    try {
      return JSON.parse(localStorage.getItem(ME) ?? 'null')
    } catch {
      return null
    }
  }

  async function enter(who: Me) {
    localStorage.setItem(ME, JSON.stringify(who))
    await myBooks.load(who.email)
    me = who
  }

  async function connect() {
    api.get<AuthConfig>('/auth/config').then((c) => (fakeAi = c.fakeAi)).catch(() => {})
    try {
      await enter(await api.get<Me>('/me'))
      await ai.finishLogin() // връщане от входа в OpenRouter
      void flushSessions() // ако има сесии четене, записани без интернет
      void myBooks.refresh()
    } catch (e) {
      const offline = e instanceof ApiError && e.code === 'offline'
      const last = savedMe()
      if (offline && last && !me) await enter(last)
      else if (!offline) {
        me = null // сесията е изтекла
        localStorage.removeItem(ME)
      }
    }
  }

  onMount(async () => {
    await connect()
    checking = false
  })

  // Изход: в браузъра не остава нищо от студента.
  function leave() {
    me = null
    localStorage.removeItem(ME)
    ai.forget()
    questions.forget()
    summaries.forget()
    myBooks.clear().catch(() => {})
    replace('/')
  }

  // Начало: при изтеглените книги, ако има такива, иначе при търсенето.
  $effect(() => {
    if (me && router.route.name === 'start')
      replace(myBooks.list.length || connection.offline ? '/books' : '/search')
  })

  // Има ли нов отговор от библиотеката: пита се при вход, при всяко връщане
  // в приложението и на 5 минути. Без връзка просто остава старото число.
  const student = $derived(!!me?.profileComplete && me.role === 'student')
  function checkAnswers() {
    if (!student || document.visibilityState !== 'visible') return
    questions.load().catch(() => {})
    void myBooks.refresh()
  }
  $effect(() => {
    checkAnswers()
    const timer = setInterval(checkAnswers, 5 * 60_000)
    return () => clearInterval(timer)
  })

  const titles: Record<string, string> = {
    books: 'Мои книги',
    book: 'Книга',
    search: 'Търсене',
    ask: 'Питай библиотеката',
    account: 'Профил',
  }
</script>

<svelte:document onvisibilitychange={checkAnswers} />
<svelte:window ononline={connect} />

{#if fakeAi}
  <p class="test-bar">Пробен сървър: входът в OpenRouter и отговорите на ИИ тук са измислени.</p>
{/if}
{#if insideApp()}<OutsideLinks />{/if}
{#if checking}
  <p class="center muted">Зареждане…</p>
{:else if connection.offline && !me}
  <div class="center">
    <p class="error">{noConnection}</p>
    <button onclick={connect}>Опитай пак</button>
  </div>
{:else if !me}
  <Login onLogin={enter} />
{:else if !me.profileComplete}
  <main class="page narrow"><Profile firstTime={true} onSaved={enter} /></main>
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
      <button class="icon" aria-label="Назад" onclick={() => (history.length > 1 ? history.back() : replace('/'))}>←</button>
    {/if}
    <h1>{titles[router.route.name]}</h1>
    <button class="icon" aria-label={theme.dark ? 'Светла тема' : 'Тъмна тема'} title={theme.dark ? 'Светла тема' : 'Тъмна тема'}
      onclick={() => theme.toggle()}>{theme.dark ? '☀️' : '🌙'}</button>
  </header>
  <main class="page" class:wide={router.route.name === 'search' || router.route.name === 'books'}>
    {#if connection.offline}
      <p class="card notice offline" role="status">
        <span>{noConnection} Изтеглените книги се четат и така.</span>
        <button onclick={connect}>Опитай пак</button>
      </p>
    {/if}
    {#if router.route.name === 'book'}
      {#key router.route.id}<Book id={router.route.id} summary={router.route.summary} />{/key}
    {:else if router.route.name === 'search'}
      <Search q={router.route.q} filters={router.route.filters} />
    {:else if router.route.name === 'ask' && student}
      <Ask about={router.route.about} />
    {:else if router.route.name === 'account'}
      <Account {me} onLogout={leave} onChanged={enter} />
    {:else}
      <MyBooks />
    {/if}
  </main>
  <nav class="tabs" aria-label="Раздели">
    <span class="brand"><img src="/favicon.svg" alt="" width="32" height="32" /> Библиотека ТрУ</span>
    <a href="#/books" class:active={router.route.name === 'books'}>📚<span>Мои книги</span></a>
    <a href="#/search" class:active={router.route.name === 'search'}>🔎<span>Търсене</span></a>
    {#if student}
      <a href="#/ask" class:active={router.route.name === 'ask'}>
        💬<span>Питай</span>
        {#if questions.unread}<b class="badge" aria-label={`Нови отговори: ${questions.unread}`}>{questions.unread}</b>{/if}
      </a>
    {/if}
    <a href="#/account" class:active={router.route.name === 'account'}>👤<span>Профил</span></a>
  </nav>
  <SummaryDialog />
  </div>
{/if}
