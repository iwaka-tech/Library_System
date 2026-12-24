// Тестове за текстовете около „Питай библиотеката“.
import assert from 'node:assert/strict'
import test from 'node:test'
import { aboutText, dateBg, splitLinks } from '../src/lib/questionText.ts'

test('„Относно“ събира каквото се знае', () => {
  assert.equal(aboutText('Лекции по химия', 'Мария Петрова', 2024), '„Лекции по химия“ – Мария Петрова, 2024')
  assert.equal(aboutText('Лекции по химия', '', 0), '„Лекции по химия“')
  assert.equal(aboutText('', 'https://doi.org/10.1/x'), '„Без заглавие“ – https://doi.org/10.1/x')
})

test('дългото заглавие се съкращава, но DOI остава', () => {
  const doi = 'https://doi.org/10.1016/j.example.2024.01.001'
  const about = aboutText('Дума '.repeat(100), 'Smith, J.', 2024, doi)
  assert.ok(about.length <= 300, String(about.length))
  assert.ok(about.endsWith(`…“ – Smith, J., 2024, ${doi}`), about)
  assert.ok(aboutText('Т'.repeat(300), 'А'.repeat(300)).length <= 300)
  // Точно колкото се побира - без многоточие.
  assert.equal(aboutText('Т'.repeat(295)), `„${'Т'.repeat(295)}“`)
})

test('адресите в отговора стават връзки', () => {
  assert.deepEqual(splitLinks('Вижте https://example.org/a?b=1&c=2.'), [
    { text: 'Вижте ' },
    { text: 'https://example.org/a?b=1&c=2', url: 'https://example.org/a?b=1&c=2' },
    { text: '.' },
  ])
  const urls = (text: string) => splitLinks(text).flatMap((p) => p.url ?? [])
  assert.deepEqual(urls('(https://example.org/x).'), ['https://example.org/x'])
  assert.deepEqual(urls('https://bg.example.org/Library_(computing), и'), ['https://bg.example.org/Library_(computing)'])
  assert.deepEqual(urls('„https://example.org“'), ['https://example.org'])
  assert.deepEqual(urls('http://a.bg\nhttps://b.bg'), ['http://a.bg', 'https://b.bg'])
})

test('друго не става връзка, а текстът остава цял', () => {
  for (const text of ['', 'без адрес', 'javascript:alert(1)', 'ftp://x.bg www.x.bg', '<a href="x">'])
    assert.deepEqual(splitLinks(text), text ? [{ text }] : [])
  const text = 'Първо (https://a.bg/x), после https://b.bg!\nКрай'
  assert.equal(splitLinks(text).map((p) => p.text).join(''), text)
})

test('датата е по български', () => {
  assert.equal(dateBg('2026-12-24'), '24.12.2026')
})
