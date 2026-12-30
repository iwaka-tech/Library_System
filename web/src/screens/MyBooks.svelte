<script lang="ts">
  // „Мои книги“: изтеглените на това устройство. Работи и без интернет.
  import { connection } from '../lib/connection.svelte'
  import { humanSize } from '../lib/api'
  import { LOAN_DAYS, myBooks, type MyBook } from '../lib/myBooks.svelte'
  import BookCard from '../components/BookCard.svelte'

  const books = $derived([...myBooks.list].sort((a, b) => b.openedAt - a.openedAt)) // последно четените отгоре
  const downloads = $derived(Object.values(myBooks.downloads))
  const size = $derived(books.reduce((sum, b) => sum + b.edition.size, 0))

  // Safari на iPhone изтрива данните на сайт, който не е отварян 7 дни -
  // освен ако е добавен към началния екран.
  const inSafari = /\b(?:iPhone|iPad)\b/.test(navigator.userAgent) && !(navigator as Navigator & { standalone?: boolean }).standalone

  const until = (b: MyBook) => new Date(b.until).toLocaleDateString('bg-BG', { day: 'numeric', month: 'long' })
  function remove(b: MyBook) {
    if (confirm(`„${b.edition.title}“ ще се махне от това устройство. Докъде сте стигнали, остава запазено.`)) void myBooks.remove(b.id)
  }
</script>

<div class="stack">
  {#if myBooks.gone.length}
    <p class="card notice">Вече не са в библиотеката и са махнати оттук: {myBooks.gone.map((t) => `„${t}“`).join(', ')}.</p>
  {/if}

  {#each downloads as d (d.edition.id)}
    <div class="card">
      <strong>{d.edition.title}</strong>
      <progress max="100" value={d.percent}>{d.percent} %</progress>
      <span class="muted small">Изтегля се… {d.percent} % от {humanSize(d.edition.size)}
        <button class="link" onclick={() => myBooks.cancel(d.edition.id)}>Спри</button>
      </span>
    </div>
  {/each}

  {#if books.length}
    <ul class="grid-list">
      {#each books as b (b.id)}
        {@const page = Number(b.position)}
        <li>
          <BookCard edition={b.edition}>
            {#snippet progress()}
              {#if connection.offline && myBooks.expired(b)}
                <p class="error small">Срокът без интернет изтече. Свържете се, за да продължите.</p>
              {:else if page > 1}
                <div class="reading">
                  {#if b.pages}<progress max={b.pages} value={page} aria-label="Прочетено"></progress>{/if}
                  <span class="muted small">стр. {page}{b.pages ? ` от ${b.pages}` : ''}</span>
                </div>
              {/if}
              {#if connection.offline && !myBooks.expired(b)}<p class="muted small">Без интернет – до {until(b)}</p>{/if}
            {/snippet}
            {#snippet actions()}
              <button class="remove" onclick={() => remove(b)} aria-label={`Махни „${b.edition.title}“ от устройството`} title="Махни от устройството">🗑</button>
            {/snippet}
          </BookCard>
        </li>
      {/each}
    </ul>
    <p class="muted small">
      Четат се и без интернет – до {LOAN_DAYS} дни след последната връзка. Заемат {humanSize(size)} на това устройство и се
      отварят само в приложението.
    </p>
    {#if inSafari}
      <p class="card notice small">
        На iPhone и iPad добавете приложението към началния екран (Сподели → „Към начален екран“). Иначе Safari изтрива
        изтеглените книги, ако не го отворите 7 дни.
      </p>
    {/if}
  {:else if !downloads.length}
    <div class="card empty">
      <strong>Тук са книгите, които изтеглите</strong>
      <p class="muted">Намерете книга в „Търсене“ и натиснете „Изтегли“. После се чете и без интернет.</p>
      <a class="button primary" href="#/search">🔎 Намерете книга</a>
    </div>
  {/if}
</div>
