// Тестове на изтеглените книги: рязане на парчета, шифроване, четене на части.
import assert from 'node:assert/strict'
import test from 'node:test'
import { ChunkedFile, newKey, seal, toChunks, unseal } from '../src/lib/bookVault.ts'

const SIZE = 8 // в приложението парчето е 1 MB, а тук - колкото да се вижда
const bytes = (from: number, count: number) => Uint8Array.from({ length: count }, (_, i) => from + i)

// Поток, който дава данните на порции с дадените дължини.
function stream(data: Uint8Array, portions: number[]): ReadableStream<Uint8Array> {
  let at = 0
  return new ReadableStream({
    pull(controller) {
      const n = portions.shift()
      if (n === undefined) return controller.close()
      controller.enqueue(data.slice(at, (at += n)))
    },
  })
}
async function all(chunks: AsyncIterable<Uint8Array>) {
  const list: number[][] = []
  for await (const c of chunks) list.push([...c])
  return list
}

test('порциите от мрежата стават равни парчета', async () => {
  const data = bytes(0, 20)
  const expected = [[...bytes(0, 8)], [...bytes(8, 8)], [...bytes(16, 4)]]
  for (const portions of [[20], [1, 2, 17], [8, 8, 4], [3, 0, 13, 4], Array(20).fill(1)])
    assert.deepEqual(await all(toChunks(stream(data, [...portions]), SIZE)), expected, String(portions))
  assert.deepEqual(await all(toChunks(stream(bytes(0, 16), [16]), SIZE)), expected.slice(0, 2)) // без празно накрая
  assert.deepEqual(await all(toChunks(stream(data, []), SIZE)), [])
})

test('спре ли изтеглянето, спира и мрежата', async () => {
  let cancelled = false
  const endless = new ReadableStream<Uint8Array>({
    pull: (c) => c.enqueue(bytes(0, SIZE)),
    cancel: () => void (cancelled = true),
  })
  for await (const _ of toChunks(endless, SIZE)) break
  assert.ok(cancelled)
})

test('парчето се отваря само на своето място и със своя ключ', async () => {
  const key = await newKey()
  const sealed = await seal(key, 5, 0, bytes(1, 6))
  assert.notDeepEqual([...new Uint8Array(sealed.data)].slice(0, 6), [...bytes(1, 6)])
  assert.deepEqual([...(await unseal(key, 5, 0, sealed))], [...bytes(1, 6)])
  await assert.rejects(unseal(key, 5, 1, sealed)) // друго парче
  await assert.rejects(unseal(key, 6, 0, sealed)) // друга книга
  await assert.rejects(unseal(await newKey(), 5, 0, sealed))
  new Uint8Array(sealed.data)[2] ^= 1
  await assert.rejects(unseal(key, 5, 0, sealed)) // пипнато
})

test('ключът не може да се прочете от JavaScript', async () => {
  await assert.rejects(crypto.subtle.exportKey('raw', await newKey()))
})

test('четецът получава точно поисканите байтове', async () => {
  const data = bytes(0, 21)
  const loaded: number[] = []
  const file = new ChunkedFile(data.length, async (i) => {
    loaded.push(i)
    return data.slice(i * SIZE, (i + 1) * SIZE)
  }, SIZE)
  const read = async (begin: number, end: number) => [...(await file.read(begin, end))]
  for (const [begin, end] of [[0, 3], [6, 10], [0, 21], [8, 16], [16, 21], [20, 21]])
    assert.deepEqual(await read(begin, end), [...data.slice(begin, end)], `${begin}-${end}`)
  assert.deepEqual(await read(18, 50), [18, 19, 20]) // след края няма нищо
  assert.deepEqual(await read(21, 30), [])
  assert.deepEqual(loaded, [0, 1, 2]) // всяко парче е разшифровано веднъж
})

test('в паметта стоят само последните парчета', async () => {
  let loads = 0
  const file = new ChunkedFile(100 * SIZE, async (i) => (loads++, bytes(i, SIZE)), SIZE)
  for (let i = 0; i < 10; i++) await file.read(i * SIZE, i * SIZE + 1)
  assert.equal(loads, 10)
  await file.read(9 * SIZE, 9 * SIZE + 1) // току-що четеното още го има
  assert.equal(loads, 10)
  await file.read(0, 1) // най-старото - не
  assert.equal(loads, 11)
})

test('неуспешно четене не се помни', async () => {
  let broken = true
  const file = new ChunkedFile(SIZE, async () => {
    if (broken) throw new Error('няма')
    return bytes(0, SIZE)
  }, SIZE)
  await assert.rejects(file.read(0, 2))
  broken = false
  assert.deepEqual([...(await file.read(0, 2))], [0, 1])
})
