// Тестове на текстовете за ИИ и на разпознаването на вградени прозорци.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { modelName, noQuestionsText, quotaText } from '../src/lib/aiText.ts'
import { isInsideApp } from '../src/lib/browser.ts'

test('оставащите въпроси се казват с правилното число', () => {
  assert.equal(quotaText({ limit: 50, remaining: 47 }), 'Остават 47 от 50 въпроса днес')
  assert.equal(quotaText({ limit: 50, remaining: 1 }), 'Остава 1 от 50 въпроса днес')
})

test('новите въпроси идват в полунощ по UTC', () => {
  // Часът зависи от пояса на компютъра, затова се сравнява с Date.
  const expected = new Date('2026-12-23T00:00:00Z')
  const time = `${String(expected.getHours()).padStart(2, '0')}:${String(expected.getMinutes()).padStart(2, '0')}`
  assert.ok(noQuestionsText(new Date('2026-12-22T20:30:00Z')).includes(`от ${time} ч.`))
})

test('името на модела е без доставчика и без ":free"', () => {
  assert.equal(modelName('upstage/solar-pro-3:free'), 'solar-pro-3')
  assert.equal(modelName('solar'), 'solar')
})

test('вграденият прозорец се познава, а истинският браузър - не', () => {
  const chrome = 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/156.0.0.0 Safari/537.36'
  const android = 'Mozilla/5.0 (Linux; Android 16; K) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/156.0.0.0 Mobile Safari/537.36'
  const iphone = 'Mozilla/5.0 (iPhone; CPU iPhone OS 26_0 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko)'
  for (const real of [
    chrome,
    `${chrome} Edg/156.0.0.0`,
    'Mozilla/5.0 (Windows NT 10.0; Win64; x64; rv:150.0) Gecko/20100101 Firefox/150.0',
    android,
    `${iphone} Version/26.0 Mobile/15E148 Safari/604.1`,
    `${iphone} CriOS/156.0.0.0 Mobile/15E148 Safari/604.1`,
  ])
    assert.equal(isInsideApp(real), false, real)

  for (const inside of [
    'Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Claude/19.39161.7 Chrome/156.0.8078.129 Safari/537.36 MSIX',
    'Mozilla/5.0 (Linux; Android 16; SM-S921B; wv) AppleWebKit/537.36 (KHTML, like Gecko) Version/4.0 Chrome/156.0.0.0 Mobile Safari/537.36',
    `${iphone} Mobile/15E148 [FBAN/FBIOS;FBAV/500.0.0.0]`,
    `${iphone} Mobile/15E148 Viber/25.0`,
    `${iphone} Mobile/15E148`,
  ])
    assert.equal(isInsideApp(inside), true, inside)

  // Същото име, но добавено към началния екран - нашето приложение.
  assert.equal(isInsideApp(`${iphone} Mobile/15E148`, true), false)
})
