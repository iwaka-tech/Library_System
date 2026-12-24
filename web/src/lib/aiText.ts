// Текстовете за оставащите въпроси към ИИ и за модела, който е отговорил.

export interface AiQuota {
  limit: number
  remaining: number
}

export function quotaText({ limit, remaining }: AiQuota): string {
  return remaining === 1 ? `Остава 1 от ${limit} въпроса днес` : `Остават ${remaining} от ${limit} въпроса днес`
}

// Броячът на OpenRouter се нулира в полунощ по UTC - в България това е
// 02:00 през зимата и 03:00 през лятото.
export function noQuestionsText(now = new Date()): string {
  const reset = new Date(Date.UTC(now.getUTCFullYear(), now.getUTCMonth(), now.getUTCDate() + 1))
  const two = (n: number) => String(n).padStart(2, '0')
  return `Въпросите за днес свършиха. Нови има от ${two(reset.getHours())}:${two(reset.getMinutes())} ч.`
}

// "upstage/solar-pro-3:free" -> "solar-pro-3"
export const modelName = (id: string) => id.replace(/^.*\//, '').replace(/:free$/, '')
