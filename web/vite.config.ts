import { svelte } from '@sveltejs/vite-plugin-svelte'
import { defineConfig } from 'vite'
import { VitePWA } from 'vite-plugin-pwa'

// https://vite.dev/config/
export default defineConfig({
  plugins: [
    svelte(),
    // PWA: приложението може да се добави към началния екран на телефона
    // и да се отваря без интернет (кешира се от service worker).
    VitePWA({
      registerType: 'autoUpdate',
      injectRegister: false, // регистрира се ръчно в main.ts
      includeAssets: ['favicon.svg', 'apple-touch-icon.png'],
      manifest: {
        name: 'Библиотека на Тракийския университет',
        short_name: 'Библиотека ТрУ',
        description: 'Електронни издания на университетската библиотека',
        lang: 'bg',
        start_url: '/',
        display: 'standalone',
        background_color: '#ffffff',
        theme_color: '#1f5d99',
        icons: [
          { src: 'icon-192.png', sizes: '192x192', type: 'image/png' },
          { src: 'icon-512.png', sizes: '512x512', type: 'image/png' },
          { src: 'icon-512.png', sizes: '512x512', type: 'image/png', purpose: 'maskable' },
        ],
      },
      workbox: {
        // Новата версия веднага поема (без да чака всички раздели да се
        // затворят), а registerSW в main.ts презарежда страницата.
        skipWaiting: true,
        clientsClaim: true,
        // Кешира се само самото приложение. Отговорите на сървъра (/api)
        // НЕ се кешират - в тях има лични данни и книги.
        navigateFallbackDenylist: [/^\/api\//],
        globPatterns: ['**/*.{js,css,html,svg,png,mjs}'],
        maximumFileSizeToCacheInBytes: 5 * 1024 * 1024, // pdf.js worker е голям
      },
    }),
  ],
  server: {
    // При разработка: заявките към /api отиват към C++ сървъра.
    proxy: { '/api': 'http://127.0.0.1:8080' },
  },
})
