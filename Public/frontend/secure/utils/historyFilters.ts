export type HistoryOrder = 'asc' | 'desc'
export type TimePreset = '15m' | '1h' | '6h' | '24h' | '7d' | 'custom'
export type DeviceTabKey = 'overview' | 'telemetry' | 'events' | 'photos' | 'leaks' | 'ir_commands' | 'config' | 'diagnostics'

export interface HistoryQueryState {
  startAt?: string | null
  endAt?: string | null
  limit?: number | null
  offset?: number | null
  order?: HistoryOrder | null
  filters?: Record<string, string | number | boolean | null | undefined>
}

export interface DeviceTabVisibility {
  hasSensorHistory: boolean
  hasImpactHistory: boolean
  deviceType?: string
}

export interface DeviceTab {
  key: DeviceTabKey
  label: string
}

const DEVICE_TABS: DeviceTab[] = [
  { key: 'overview', label: 'Обзор' },
  { key: 'telemetry', label: 'Телеметрия' },
  { key: 'events', label: 'События' },
  { key: 'photos', label: 'Фото' },
  { key: 'leaks', label: 'Утечки' },
  { key: 'ir_commands', label: 'ИК команды' },
  { key: 'config', label: 'Конфигурация' },
  { key: 'diagnostics', label: 'Диагностика' }
]

const PRESET_MINUTES: Record<Exclude<TimePreset, 'custom'>, number> = {
  '15m': 15,
  '1h': 60,
  '6h': 360,
  '24h': 1440,
  '7d': 10080
}

export function buildHistoryQuery(state: HistoryQueryState): Record<string, string | number | boolean> {
  const query: Record<string, string | number | boolean> = {}
  appendQueryValue(query, 'start_at', state.startAt)
  appendQueryValue(query, 'end_at', state.endAt)
  appendQueryValue(query, 'limit', state.limit)
  appendQueryValue(query, 'offset', state.offset)
  appendQueryValue(query, 'order', state.order)

  for (const [key, value] of Object.entries(state.filters ?? {})) {
    appendQueryValue(query, key, value)
  }

  return query
}

export function resolvePresetRange(
  preset: TimePreset,
  now = new Date()
): { startAt: string | null; endAt: string | null } {
  if (preset === 'custom') {
    return { startAt: null, endAt: null }
  }

  const minutes = PRESET_MINUTES[preset]
  const endAt = new Date(now)
  const startAt = new Date(endAt.getTime() - minutes * 60_000)
  return {
    startAt: toDatetimeLocalValue(startAt),
    endAt: toDatetimeLocalValue(endAt)
  }
}

export function toApiDateTime(value: string | null | undefined): string | null {
  if (!value) {
    return null
  }

  const date = new Date(value)
  return Number.isNaN(date.getTime()) ? null : date.toISOString()
}

export function toDatetimeLocalValue(date: Date): string {
  const offsetMs = date.getTimezoneOffset() * 60_000
  return new Date(date.getTime() - offsetMs).toISOString().slice(0, 16)
}

export function buildDeviceTabs(visibility: DeviceTabVisibility): DeviceTab[] {
  return DEVICE_TABS.filter((tab) => {
    if (tab.key === 'telemetry') return visibility.hasSensorHistory
    if (tab.key === 'events') return visibility.hasImpactHistory
    if (tab.key === 'photos') return visibility.deviceType === 'MotionCamera'
    if (tab.key === 'leaks') return visibility.deviceType === 'WaterLeakSensor'
    if (tab.key === 'ir_commands') return visibility.deviceType === 'IRController'
    return true
  })
}

function appendQueryValue(
  query: Record<string, string | number | boolean>,
  key: string,
  value: string | number | boolean | null | undefined
): void {
  if (value === null || value === undefined || value === '') {
    return
  }
  query[key] = value
}
