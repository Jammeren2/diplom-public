import { describe, expect, it } from 'vitest'
import { buildDeviceTabs, buildHistoryQuery, resolvePresetRange, toApiDateTime } from '~/utils/historyFilters'

describe('history filters', () => {
  it('builds query params without empty values', () => {
    expect(
      buildHistoryQuery({
        startAt: '2026-05-18T01:00:00.000Z',
        endAt: '',
        limit: 200,
        offset: 0,
        order: 'desc',
        filters: {
          severity: 'strong',
          min_acceleration: '',
          max_vbat: 3.8
        }
      })
    ).toEqual({
      start_at: '2026-05-18T01:00:00.000Z',
      limit: 200,
      offset: 0,
      order: 'desc',
      severity: 'strong',
      max_vbat: 3.8
    })
  })

  it('resolves preset ranges and API datetimes', () => {
    const range = resolvePresetRange('1h', new Date('2026-05-18T10:00:00.000Z'))

    expect(toApiDateTime(range.startAt)).toBe('2026-05-18T09:00:00.000Z')
    expect(toApiDateTime(range.endAt)).toBe('2026-05-18T10:00:00.000Z')
  })

  it('hides telemetry and event tabs only when no history exists', () => {
    expect(buildDeviceTabs({ hasSensorHistory: false, hasImpactHistory: false }).map((tab) => tab.key)).toEqual([
      'overview',
      'config',
      'diagnostics'
    ])
    expect(buildDeviceTabs({ hasSensorHistory: true, hasImpactHistory: false }).map((tab) => tab.key)).toContain(
      'telemetry'
    )
    expect(buildDeviceTabs({ hasSensorHistory: false, hasImpactHistory: true }).map((tab) => tab.key)).toContain(
      'events'
    )
  })
})
