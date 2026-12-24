/// <reference types="vite-plugin-pwa/client" />
import { mount } from 'svelte'
import { registerSW } from 'virtual:pwa-register'
import './app.css'
import App from './App.svelte'

const app = mount(App, { target: document.getElementById('app')! })

// Service worker-ът пази приложението за работа без интернет. Когато на
// сървъра има нова версия, той я изтегля и страницата се презарежда сама
// (иначе студентът би виждал старата версия до следващото отваряне).
registerSW({ immediate: true })

export default app
