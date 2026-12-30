<script lang="ts">
  import { api } from '../lib/api'
  import { myBooks } from '../lib/myBooks.svelte'
  import { questions } from '../lib/questions.svelte'
  import { theme, type ThemeChoice } from '../lib/theme.svelte'
  import type { Me } from '../lib/types'
  import AiConnect from '../components/AiConnect.svelte'
  import Profile from './Profile.svelte'

  let { me, onLogout, onChanged }: { me: Me; onLogout: () => void; onChanged: (me: Me) => void } = $props()
  let error = $state('')

  const THEMES: [ThemeChoice, string][] = [
    ['auto', 'Като на устройството'],
    ['light', 'Светла'],
    ['dark', 'Тъмна'],
  ]

  async function logout() {
    // Компютърът може да е общ, затова при изход от браузъра се изтрива всичко:
    // и изтеглените книги, и ключовете на анонимните въпроси (сървърът не знае,
    // че са негови, и не може да ги върне).
    const lost = [
      myBooks.list.length && 'Изтеглените книги ще се махнат от това устройство.',
      questions.list.some((q) => q.anonymous) && 'Вече няма да виждате отговорите на анонимните си въпроси.',
    ].filter(Boolean)
    if (lost.length && !confirm(`${lost.join('\n')}\nИзлизате ли?`)) return
    await api.post('/auth/logout').catch(() => {})
    onLogout()
  }

  async function deleteAccount() {
    if (!confirm('Профилът, бележките, отметките, въпросите към библиотеката и докъде сте стигнали в книгите ще бъдат изтрити. Продължавате ли?')) return
    try {
      await api.del('/me')
      onLogout()
    } catch (e) {
      error = (e as Error).message
    }
  }
</script>

<div class="stack">
  <div class="card">
    {#if me.name}<strong>{me.name}</strong>{/if}
    <span class={me.name ? 'muted' : ''}>{me.email}</span>
  </div>
  <!-- Настройките са преди данните: формата е дълга, а се попълва веднъж. -->
  <h3>Обяснения от ИИ</h3>
  <AiConnect />
  <h3>Тема</h3>
  <fieldset class="choices" aria-label="Тема">
    {#each THEMES as [value, label] (value)}
      <label><input type="radio" name="theme" checked={theme.choice === value} onchange={() => theme.set(value)} /> {label}</label>
    {/each}
  </fieldset>
  {#if me.role === 'student'}
    <h3>Моите данни</h3>
    <Profile firstTime={false} onSaved={onChanged} />
  {/if}
  <button onclick={logout}>Изход</button>
  {#if me.role === 'student'}
    <button class="danger" onclick={deleteAccount}>Изтрий профила ми</button>
  {/if}
  {#if error}<p class="error" role="alert">{error}</p>{/if}
</div>
