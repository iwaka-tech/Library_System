// Фалшив OpenRouter - за да се пробва приложението без акаунт и без интернет.
//
//   node server/tools/fake-ai.mjs            (слуша на http://127.0.0.1:8095)
//   LibraryServer --dev --ai-url http://127.0.0.1:8095 ...
//
// Има го целия път: страница за вход, смяна на еднократния код срещу ключ,
// брояч на въпросите и отговор дума по дума. Думи във въпроса или в
// маркирания откъс, които предизвикват нещо по-особено:
//   „дълъг“   - отговор, по-дълъг от панела;
//   „лимит“   - въпросите за деня свършват (до рестарт);
//   „зает“    - избраният модел е зает;
//   „изтекъл“ - ключът вече не важи.
// На „Резюме“ отговаря с измислено резюме, а за книга с „непозната“ в
// заглавието - с НЯМА.
import { createHash, randomBytes } from 'node:crypto'
import { createServer } from 'node:http'

const PORT = Number(process.argv[2] ?? 8095)
const KEY = 'test-key-123'
const LIMIT = 50
const MODELS = ['test/model-a:free', 'test/model-b:free', 'test/model-c:free']

const codes = new Map() // еднократен код -> отпечатъкът (challenge), с който е поискан
let used = 0
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))
const escapeHtml = (s) => s.replace(/[&<>"]/g, (c) => `&#${c.charCodeAt(0)};`)

createServer(async (req, res) => {
  const url = new URL(req.url, `http://127.0.0.1:${PORT}`)
  let body = ''
  for await (const chunk of req) body += chunk
  const json = (status, data) => {
    res.writeHead(status, { 'Content-Type': 'application/json' })
    res.end(JSON.stringify(data))
  }
  const fail = (status, message) => json(status, { error: { code: status, message } })

  // Страницата за вход. В истинския OpenRouter тук се влиза с Google.
  if (url.pathname === '/auth') {
    const callback = url.searchParams.get('callback_url')
    if (!callback || !URL.canParse(callback)) return fail(400, 'callback_url')
    const code = randomBytes(12).toString('hex')
    codes.set(code, url.searchParams.get('code_challenge'))
    const back = new URL(callback)
    back.searchParams.set('code', code)
    back.searchParams.set('state', url.searchParams.get('state') ?? '')
    res.writeHead(200, { 'Content-Type': 'text/html; charset=utf-8' })
    return res.end(`<!doctype html><meta name="viewport" content="width=device-width"><title>Фалшив OpenRouter</title>
      <body style="font:18px system-ui;max-width:28rem;margin:4rem auto;padding:0 1rem">
      <h1>Фалшив OpenRouter</h1>
      <p>„${escapeHtml(url.searchParams.get('key_label') ?? '')}“ иска достъп до акаунта ви.</p>
      <p><a href="${escapeHtml(back.href)}">Разреши</a></p>`)
  }
  if (url.pathname === '/auth/keys') {
    const { code, code_verifier: verifier } = JSON.parse(body)
    const ok = codes.get(code) === createHash('sha256').update(String(verifier)).digest('base64url')
    codes.delete(code)
    return ok ? json(200, { key: KEY }) : fail(403, 'Invalid code or code_verifier')
  }

  if (req.headers.authorization !== `Bearer ${KEY}`) return fail(401, 'Invalid key')
  if (url.pathname === '/key')
    return json(200, { data: { free_model_daily_requests: { used, limit: LIMIT, remaining: LIMIT - used } } })

  const messages = JSON.parse(body).messages
  const asked = messages.at(-1).content.split('</page>').at(-1) // без текста на страницата
  if (asked.includes('изтекъл')) return fail(401, 'Key expired')
  if (asked.includes('лимит')) used = LIMIT
  if (used >= LIMIT) return fail(429, 'Rate limit exceeded: free-models-per-day')
  if (asked.includes('зает')) return fail(429, 'Provider returned error')
  used++

  const model = MODELS[Math.floor(Math.random() * MODELS.length)]
  const book = /^Книга: „(.+?)“/.exec(asked)?.[1]
  const summary = asked.includes('Напиши резюмето') &&
    (book.includes('непозната')
      ? 'НЯМА'
      : `„${book}“ въвежда в темата стъпка по стъпка: основните понятия, как са свързани и къде се срещат на практика. ` +
        'Всяка глава завършва с примери и въпроси за самопроверка. Подходяща е за студенти в първите курсове. ' +
        `(Пробен текст без истински ИИ; материалът беше ${asked.length} знака.)`)
  const passage = /<passage>\n([^]*?)\n<\/passage>/.exec(messages.map((m) => m.content).join('\n'))?.[1]
  const answer =
    summary ||
    `Това е пробен отговор (без истински ИИ). ` +
      (passage ? `Откъсът започва с: „${passage.slice(0, 60)}“. ` : 'Въпросът е за цялата страница. ') +
      `Съобщения в разговора: ${messages.length}.\n\n- първа точка\n- втора точка` +
      (asked.includes('дълъг') ? '\n\nОще малко текст, за да не се събира отговорът в панела.'.repeat(12) : '')
  res.writeHead(200, { 'Content-Type': 'text/event-stream' })
  const send = (data) => res.write(`data: ${typeof data === 'string' ? data : JSON.stringify(data)}\n\n`)
  let gone = false
  res.on('close', () => (gone = true))
  res.write(': OPENROUTER PROCESSING\n\n') // така и истинският показва, че още избира модел
  await sleep(1200)
  for (const word of answer.split(/(?<= )/)) {
    if (gone) return console.log('прекъснато от клиента')
    send({ model, choices: [{ delta: { content: word } }] })
    await sleep(80)
  }
  send({ model, choices: [{ delta: {}, finish_reason: 'stop' }] })
  send('[DONE]')
  res.end()
}).listen(PORT, '127.0.0.1', () => console.log(`Фалшив OpenRouter: http://127.0.0.1:${PORT}`))
