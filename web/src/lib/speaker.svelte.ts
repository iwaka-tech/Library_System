// Изговаря кратък текст (маркиран откъс, отговор на ИИ) изречение по
// изречение. За цялата страница е ReadingPanel - той следи и текста.
import { downloadStatus } from './aiFiles'
import { isCyrillic, speakable, splitSentences } from './pageText'
import { claimAudio, pauseAudio, playBlob } from './player'
import { loadVoice, synthesize } from './speech'

export class Speaker {
  playing = $state(false)
  status = $state('')
  error = $state('')
  #run = 0

  toggle(text: string) {
    if (this.playing) this.stop()
    else void this.play(text)
  }

  async play(text: string) {
    const run = ++this.#run
    this.playing = true
    this.error = ''
    claimAudio(this.stop)
    const lang = isCyrillic([text]) ? 'bg' : 'en'
    const sentences = text
      .split(/\n+/)
      .flatMap((p) => splitSentences(p, lang))
      .map(speakable)
      .filter((s) => /[\p{L}\p{N}]/u.test(s))
    try {
      this.status = 'Зареждане на гласа…'
      await loadVoice(lang, downloadStatus('Сваляне на гласа', (s) => (this.status = s)))
      if (run !== this.#run) return
      this.status = ''
      let next = sentences.length ? synthesize(lang, sentences[0]) : null
      for (let i = 0; next; i++) {
        const sound: Blob = await next
        if (run !== this.#run) return
        // Следващото изречение се смята, докато се слуша това.
        next = i + 1 < sentences.length ? synthesize(lang, sentences[i + 1]) : null
        next?.catch(() => {})
        await playBlob(sound)
        if (run !== this.#run) return
      }
      this.stop()
    } catch (e) {
      if (run !== this.#run) return
      this.stop()
      this.error = (e as Error).message
    }
  }

  stop = () => {
    this.#run++
    this.playing = false
    this.status = ''
    pauseAudio(this.stop)
  }
}
