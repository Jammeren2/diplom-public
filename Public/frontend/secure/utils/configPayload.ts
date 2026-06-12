import type { JsonObject } from '~/types/api'

export type ConfigFieldType = 'number' | 'boolean'

export interface ConfigField {
  key: string
  label: string
  type: ConfigFieldType
  step?: string
  min?: string
  max?: string
  description: string
  /** Value used when the key is missing in the stored configuration. */
  defaultValue?: boolean
  /** Backend default shown as a hint when the input is left empty. */
  placeholder?: string
}

export const impactConfigFields: ConfigField[] = [
  {
    key: 'imu_freq',
    label: 'IMU, Гц',
    type: 'number',
    min: '1',
    max: '1000',
    step: '1',
    description: 'Частота опроса IMU'
  },
  {
    key: 'light_threshold_g',
    label: 'Легкий удар, g',
    type: 'number',
    min: '0.01',
    step: '0.01',
    description: 'Порог легкого удара'
  },
  {
    key: 'strong_threshold_g',
    label: 'Сильный удар, g',
    type: 'number',
    min: '0.01',
    step: '0.01',
    description: 'Порог сильного удара'
  },
  {
    key: 'buzzer_enabled',
    label: 'Зуммер',
    type: 'boolean',
    description: 'Звуковая индикация'
  }
]

export const airConfigFields: ConfigField[] = [
  {
    key: 'sample_interval_ms',
    label: 'Сэмплинг, мс',
    type: 'number',
    min: '100',
    max: '600000',
    step: '100',
    description: 'Интервал чтения датчиков'
  },
  {
    key: 'publish_interval_ms',
    label: 'Публикация, мс',
    type: 'number',
    min: '100',
    max: '600000',
    step: '100',
    description: 'Интервал отправки измерений'
  },
  {
    key: 'status_interval_ms',
    label: 'Статус, мс',
    type: 'number',
    min: '100',
    max: '600000',
    step: '100',
    description: 'Интервал heartbeat'
  },
  {
    key: 'mq_enabled_mask',
    label: 'MQ mask',
    type: 'number',
    min: '0',
    max: '255',
    step: '1',
    description: 'Битовая маска MQ-каналов'
  },
  {
    key: 'battery_divider_ratio',
    label: 'Делитель АКБ',
    type: 'number',
    min: '0.01',
    step: '0.01',
    description: 'Коэффициент делителя напряжения'
  },
  {
    key: 'battery_empty_voltage',
    label: 'АКБ 0%, В',
    type: 'number',
    min: '0.01',
    step: '0.01',
    description: 'Напряжение пустой батареи'
  },
  {
    key: 'battery_full_voltage',
    label: 'АКБ 100%, В',
    type: 'number',
    min: '0.01',
    step: '0.01',
    description: 'Напряжение полной батареи'
  },
  {
    key: 'buzzer_enabled',
    label: 'Зуммер',
    type: 'boolean',
    description: 'Звуковая индикация'
  },
  {
    key: 'alert_co2_enabled',
    label: 'Алерт CO2',
    type: 'boolean',
    defaultValue: true,
    description: 'Уведомления при превышении CO2'
  },
  {
    key: 'alert_co2_weak',
    label: 'CO2 слабый алерт, ppm',
    type: 'number',
    min: '1',
    step: '1',
    placeholder: '1500',
    description: 'Порог слабого алерта по CO2'
  },
  {
    key: 'alert_co2_strong',
    label: 'CO2 сильный алерт, ppm',
    type: 'number',
    min: '1',
    step: '1',
    placeholder: '2000',
    description: 'Порог сильного алерта по CO2'
  },
  {
    key: 'alert_temperature_enabled',
    label: 'Алерт температуры',
    type: 'boolean',
    description: 'Уведомления при превышении температуры'
  },
  {
    key: 'alert_temperature_weak',
    label: 'Темп. слабый алерт, °C',
    type: 'number',
    step: '0.1',
    placeholder: '30',
    description: 'Порог слабого алерта по температуре'
  },
  {
    key: 'alert_temperature_strong',
    label: 'Темп. сильный алерт, °C',
    type: 'number',
    step: '0.1',
    placeholder: '35',
    description: 'Порог сильного алерта по температуре'
  },
  {
    key: 'alert_humidity_enabled',
    label: 'Алерт влажности',
    type: 'boolean',
    description: 'Уведомления при превышении влажности'
  },
  {
    key: 'alert_humidity_weak',
    label: 'Влажн. слабый алерт, %',
    type: 'number',
    min: '0',
    max: '100',
    step: '0.1',
    placeholder: '70',
    description: 'Порог слабого алерта по влажности'
  },
  {
    key: 'alert_humidity_strong',
    label: 'Влажн. сильный алерт, %',
    type: 'number',
    min: '0',
    max: '100',
    step: '0.1',
    placeholder: '85',
    description: 'Порог сильного алерта по влажности'
  },
  {
    key: 'alert_pressure_enabled',
    label: 'Алерт давления',
    type: 'boolean',
    description: 'Уведомления при превышении давления'
  },
  {
    key: 'alert_pressure_weak',
    label: 'Давл. слабый алерт, гПа',
    type: 'number',
    min: '1',
    step: '0.5',
    placeholder: '1030',
    description: 'Порог слабого алерта по давлению'
  },
  {
    key: 'alert_pressure_strong',
    label: 'Давл. сильный алерт, гПа',
    type: 'number',
    min: '1',
    step: '0.5',
    placeholder: '1050',
    description: 'Порог сильного алерта по давлению'
  }
]

export const motionConfigFields: ConfigField[] = [
  {
    key: 'distance_sensitivity_cm',
    label: 'Чувствительность, см',
    type: 'number',
    min: '0.5',
    max: '450',
    step: '0.5',
    description: 'Отклонение от базовой линии для триггера фото'
  },
  {
    key: 'measure_interval_ms',
    label: 'Интервал измерения, мс',
    type: 'number',
    min: '50',
    max: '600000',
    step: '50',
    description: 'Интервал опроса ультразвукового датчика'
  },
  {
    key: 'jpeg_quality',
    label: 'Качество JPEG (4–63)',
    type: 'number',
    min: '4',
    max: '63',
    step: '1',
    description: 'Качество OV2640 JPEG (меньше = лучше качество)'
  },
  {
    key: 'led_flash_enabled',
    label: 'Вспышка LED',
    type: 'boolean',
    description: 'Включить вспышку при захвате фото'
  }
]

export const irConfigFields: ConfigField[] = [
  {
    key: 'default_temp',
    label: 'Температура по умолчанию, °C',
    type: 'number',
    min: '16',
    max: '30',
    step: '1',
    description: 'Целевая температура кондиционера'
  },
  {
    key: 'poll_interval_ms',
    label: 'Интервал опроса команд, мс',
    type: 'number',
    min: '500',
    max: '600000',
    step: '500',
    description: 'Интервал проверки очереди ИК команд'
  }
]

export const leakConfigFields: ConfigField[] = [
  {
    key: 'temp_min',
    label: 'Темп. мин, °C',
    type: 'number',
    step: '0.1',
    description: 'Нижний критический порог температуры'
  },
  {
    key: 'temp_max',
    label: 'Темп. макс, °C',
    type: 'number',
    step: '0.1',
    description: 'Верхний критический порог температуры'
  },
  {
    key: 'pressure_min',
    label: 'Давление мин',
    type: 'number',
    step: '0.5',
    description: 'Нижний критический порог давления'
  },
  {
    key: 'pressure_max',
    label: 'Давление макс',
    type: 'number',
    step: '0.5',
    description: 'Верхний критический порог давления'
  },
  {
    key: 'leak_adc_threshold',
    label: 'Порог ADC протечки',
    type: 'number',
    min: '0',
    max: '1024',
    step: '1',
    description: 'ADC HW-038 выше которого фиксируется вода'
  },
  {
    key: 'sample_interval_ms',
    label: 'Интервал сэмплинга, мс',
    type: 'number',
    min: '100',
    max: '600000',
    step: '100',
    description: 'Интервал чтения датчиков'
  },
  {
    key: 'buzzer_enabled',
    label: 'Зуммер',
    type: 'boolean',
    description: 'Звуковая сигнализация при тревоге'
  }
]

export function getConfigFields(deviceType: string): ConfigField[] {
  if (deviceType === 'ImpactDetector') return impactConfigFields
  if (deviceType === 'AirQualityStation') return airConfigFields
  if (deviceType === 'MotionCamera') return motionConfigFields
  if (deviceType === 'IRController') return irConfigFields
  if (deviceType === 'WaterLeakSensor') return leakConfigFields
  return airConfigFields
}

export function buildConfigPayload(deviceType: string, values: Record<string, unknown>): JsonObject {
  const payload: JsonObject = {}

  for (const field of getConfigFields(deviceType)) {
    const value = values[field.key]
    if (value === null || value === undefined || value === '') {
      continue
    }

    if (field.type === 'boolean') {
      payload[field.key] = Boolean(value)
      continue
    }

    const numeric = Number(value)
    if (Number.isFinite(numeric)) {
      payload[field.key] = numeric
    }
  }

  return payload
}
