export function formatDate(value: string | null | undefined): string {
  if (!value) {
    return 'нет данных'
  }

  const date = new Date(value)
  if (Number.isNaN(date.getTime())) {
    return value
  }

  return new Intl.DateTimeFormat('ru-RU', {
    dateStyle: 'short',
    timeStyle: 'medium'
  }).format(date)
}

export function formatNumber(value: string | number | null | undefined, suffix = ''): string {
  if (value === null || value === undefined || value === '') {
    return 'нет данных'
  }

  const numeric = Number(value)
  if (!Number.isFinite(numeric)) {
    return String(value)
  }

  return `${new Intl.NumberFormat('ru-RU', { maximumFractionDigits: 2 }).format(numeric)}${suffix}`
}

export function shortId(value: string): string {
  if (value.length <= 12) {
    return value
  }

  return `${value.slice(0, 8)}...${value.slice(-4)}`
}

export function isRecentlySeen(value: string | null | undefined, minutes = 10): boolean {
  if (!value) {
    return false
  }

  const timestamp = new Date(value).getTime()
  return Number.isFinite(timestamp) && Date.now() - timestamp < minutes * 60_000
}
