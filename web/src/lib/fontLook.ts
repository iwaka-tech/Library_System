// Какъв е шрифтът според името му. PDF не пази "това е удебелено", само кой
// шрифт е ползван: "ABCDEF+TimesNewRoman-Bold", а при LaTeX - "SFBX1000".
import type { Look } from './pageFlow.ts'

export function lookOf(name: string): Look {
  const font = name.replace(/^[A-Z]{6}\+/, '')
  return {
    bold: /bold|black|heavy|demi|semibd|medi(?!um)|^(CM|SF|EC|LM)(SS)?B|rtxb/i.test(font),
    italic: /ital|obli|slant|^(CM|SF|EC)(BX)?(TI|SL|BI)|rtxb?i/i.test(font),
    mono: /courier|consol|mono(?!type)|nimbusmon|typewriter|^(CM|SF|EC)TT|t1xtt|menlo|inconsolata|cascadia/i.test(font),
    math: /math|symbol|^(CM|LM)(MI|SY|EX|BSY)|^MT(MI|SY|EX|GU|-Extra)|^MS[AB]M|rtxmi|txsy|txex|euclid/i.test(font),
    scan: /glyphless|hidden|ocr/i.test(font), // така ги кръщават програмите за разпознаване
  }
}
