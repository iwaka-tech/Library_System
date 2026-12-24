// Отворено ли е приложението вътре в друга програма (Viber, Facebook,
// Claude...), а не в истински браузър?
//
// Защо има значение: при вход OpenRouter и Google проверяват дали отсреща е
// истински браузър с човек. Вграденият прозорец обикновено не минава: чака
// се дълго и накрая излиза „Verification failed“. Проверката е тяхна и не се
// поправя от нас - затова казваме предварително какво да се направи.
//
// Познаваме по името, с което прозорецът се представя (User-Agent). Това е
// предположение, затова само предупреждаваме, без да забраняваме.
const INSIDE_APP =
  /\b(?:Claude|Electron|Viber|Line|MicroMessenger|Snapchat|BytedanceWebview)\/|\b(?:FBAN|FBAV|FB_IAB|Instagram|LinkedInApp|Telegram)|; wv\)/

export function isInsideApp(userAgent: string, standalone = false): boolean {
  if (INSIDE_APP.test(userAgent)) return true
  // iPhone и iPad: всеки истински браузър пише "Safari/", а прозорецът вътре
  // в друга програма - не. Приложението, добавено към началния екран
  // (standalone), също не го пише, но то си е нашето.
  return /\b(?:iPhone|iPad)\b/.test(userAgent) && !userAgent.includes('Safari/') && !standalone
}

export const insideApp = () =>
  isInsideApp(navigator.userAgent, (navigator as Navigator & { standalone?: boolean }).standalone)
