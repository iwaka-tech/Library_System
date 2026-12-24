// Слага темата преди първото рисуване на страницата - иначе тъмната тема
// започва с бяло премигване. Отделен файл е, защото CSP не позволява скрипт
// направо в index.html. Изборът се прави в "Профил" (вж. src/lib/theme.svelte.ts).
{
  const choice = localStorage.getItem('library-theme')
  const dark = choice ? choice === 'dark' : matchMedia('(prefers-color-scheme: dark)').matches
  document.documentElement.dataset.theme = dark ? 'dark' : 'light'
}
