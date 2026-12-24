// Един общ плейър за цялото приложение: страницата, маркираният текст и
// отговорът на ИИ не бива да говорят едновременно.
const audio = new Audio()
let stopOwner: (() => void) | null = null
let speed = 1

// Който иска да говори, "взима" плейъра, а предишният спира. Вика се при
// натискане на бутон.
export function claimAudio(stop: () => void) {
  if (stopOwner !== stop) stopOwner?.()
  stopOwner = stop
  audio.pause()
  unlock()
}

export function pauseAudio(stop: () => void) {
  if (stopOwner === stop) audio.pause() // чужд звук не се спира
}

export function setSpeed(value: number) {
  speed = value
  audio.playbackRate = value
}

export function playBlob(blob: Blob): Promise<void> {
  return new Promise((resolve, reject) => {
    const url = URL.createObjectURL(blob)
    const done = () => {
      URL.revokeObjectURL(url)
      audio.onended = audio.onerror = null
      resolve()
    }
    audio.onended = done
    audio.onerror = () => {
      URL.revokeObjectURL(url)
      reject(new Error('Звукът не може да се пусне.'))
    }
    audio.src = url
    audio.playbackRate = speed
    audio.play().catch((e: Error) => {
      // Прекъсване от нова команда не е грешка.
      if (e.name === 'AbortError') done()
      else reject(new Error('Браузърът спря звука. Натиснете „Слушай“ отново.'))
    })
  })
}

// iPhone пуска звук само в отговор на докосване. Гласът обаче тръгва
// секунди по-късно, затова още при докосването пускаме миг тишина - после
// същият <audio> може да свири свободно.
let unlocked = false
function unlock() {
  if (unlocked) return
  unlocked = true
  const silence = new Uint8Array(46)
  silence.set([82, 73, 70, 70, 38, 0, 0, 0, 87, 65, 86, 69, 102, 109, 116, 32, 16, 0, 0, 0, 1, 0, 1, 0])
  silence.set([34, 86, 0, 0, 68, 172, 0, 0, 2, 0, 16, 0, 100, 97, 116, 97, 2, 0, 0, 0], 24)
  audio.src = URL.createObjectURL(new Blob([silence], { type: 'audio/wav' }))
  audio.play().catch(() => {})
}
