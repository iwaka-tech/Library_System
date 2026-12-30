<script lang="ts">
  // Вход: бутонът на Google (Google Identity Services) връща id_token,
  // който сървърът проверява. Без настроен Google клиент (при разработка и в
  // готовата папка) се показва пробен вход само с имейл.
  import { onMount } from 'svelte'
  import { api } from '../lib/api'
  import { insideApp } from '../lib/browser'
  import type { AuthConfig, Me } from '../lib/types'
  import OpenInBrowser from '../components/OpenInBrowser.svelte'

  let { onLogin }: { onLogin: (me: Me) => void } = $props()

  let config = $state<AuthConfig | null>(null)
  let error = $state('')
  let busy = $state(false)
  let devEmail = $state('')
  let devName = $state('')
  let googleButton = $state<HTMLDivElement>()

  async function signInWithGoogle(credential: string) {
    busy = true
    error = ''
    try {
      onLogin(await api.post<Me>('/auth/google', { credential }))
    } catch (e) {
      error = (e as Error).message
    } finally {
      busy = false
    }
  }

  async function devSignIn(event: SubmitEvent) {
    event.preventDefault()
    busy = true
    error = ''
    try {
      onLogin(await api.post<Me>('/auth/dev', { email: devEmail, name: devName }))
    } catch (e) {
      error = (e as Error).message
    } finally {
      busy = false
    }
  }

  function renderGoogleButton(clientId: string, domain: string) {
    const script = document.createElement('script')
    script.src = 'https://accounts.google.com/gsi/client'
    script.async = true
    script.onload = () => {
      const google = (window as any).google
      google.accounts.id.initialize({
        client_id: clientId,
        hd: domain, // предлага само университетски акаунти (сървърът пак проверява)
        callback: (r: { credential: string }) => signInWithGoogle(r.credential),
      })
      google.accounts.id.renderButton(googleButton, { size: 'large', text: 'signin_with', locale: 'bg', width: 280 })
    }
    document.head.appendChild(script)
  }

  onMount(async () => {
    try {
      config = await api.get<AuthConfig>('/auth/config')
      if (config.googleClientId) renderGoogleButton(config.googleClientId, config.domain)
    } catch (e) {
      error = (e as Error).message
    }
  })
</script>

<main class="login">
  <img src="/favicon.svg" alt="" width="72" height="72" />
  <h1>Библиотека на Тракийския университет</h1>
  <p class="muted">Влезте с университетския си имейл{config ? ` (@${config.domain})` : ''}.</p>

  {#if config?.googleClientId && insideApp()}<OpenInBrowser service="Google" />{/if}
  <div bind:this={googleButton}></div>
  {#if config && !config.googleClientId && !config.devLogin}
    <p class="error">Входът с Google още не е настроен на сървъра.</p>
  {/if}

  {#if config?.devLogin}
    <form class="card dev" onsubmit={devSignIn}>
      <strong>Пробен вход</strong>
      <small class="muted">Без парола и само на този компютър. На сървъра на университета го няма.</small>
      <input type="email" required placeholder={`ime@${config.domain}`} bind:value={devEmail} />
      <input placeholder="Име (по желание)" bind:value={devName} />
      <button class="primary" disabled={busy}>Вход</button>
    </form>
  {/if}

  {#if error}<p class="error" role="alert">{error}</p>{/if}
</main>
