import { describe, expect, it } from 'vitest'
import { buildConfigPayload } from '~/utils/configPayload'

describe('config payload', () => {
  it('keeps only ImpactDetector fields', () => {
    const payload = buildConfigPayload('ImpactDetector', {
      imu_freq: '200',
      buzzer_enabled: false,
      sample_interval_ms: '999',
      strong_threshold_g: '3.5'
    })

    expect(payload).toEqual({
      imu_freq: 200,
      buzzer_enabled: false,
      strong_threshold_g: 3.5
    })
  })

  it('keeps only AirQualityStation fields', () => {
    const payload = buildConfigPayload('AirQualityStation', {
      sample_interval_ms: '2500',
      publish_interval_ms: 5000,
      mq_enabled_mask: '31',
      buzzer_enabled: true,
      imu_freq: 100
    })

    expect(payload).toEqual({
      sample_interval_ms: 2500,
      publish_interval_ms: 5000,
      mq_enabled_mask: 31,
      buzzer_enabled: true
    })
  })
})
