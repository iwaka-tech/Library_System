// Има ли връзка със сървъра. Казва го последната заявка, а не
// navigator.onLine: телефонът може да е в мрежа, която няма интернет.
class Connection {
  offline = $state(false)
}

export const connection = new Connection()

// В готовата папка сървърът е на същия компютър - програмата „Студенти“. Тогава
// връзката прекъсва, когато тя се затвори, а интернетът няма нищо общо.
const onThisComputer = ['localhost', '127.0.0.1'].includes(location.hostname)

export const noConnection = onThisComputer
  ? 'Студентското приложение е спряно. Пуснете „Студенти“ и опитайте пак.'
  : 'Няма връзка със сървъра. Проверете интернета.'
