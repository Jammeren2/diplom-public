<template>
  <div class="space-y-6">
    <div class="flex flex-col gap-4 md:flex-row md:items-end md:justify-between">
      <div>
        <p class="label">Обзор</p>
        <h1 class="mt-1 text-3xl font-semibold text-white">Dashboard устройств</h1>
      </div>
      <div class="flex flex-wrap gap-3">
        <NuxtLink class="btn-secondary" to="/claim">
          <RadioTower class="h-4 w-4" />
          Привязать устройство
        </NuxtLink>
        <button class="btn-primary" type="button" :disabled="loading" @click="load">
          <RefreshCw class="h-4 w-4" :class="{ 'animate-spin': loading }" />
          Обновить
        </button>
      </div>
    </div>

    <div v-if="error" class="rounded-md border border-red-400/30 bg-red-500/10 px-4 py-3 text-sm text-red-100">
      {{ error }}
    </div>

    <div class="grid gap-4 md:grid-cols-2 xl:grid-cols-4">
      <MetricCard title="Устройства" :value="devices.length" hint="Все устройства текущего оператора">
        <template #icon><Cpu class="h-5 w-5" /></template>
      </MetricCard>
      <MetricCard title="Онлайн" :value="onlineCount" hint="last_seen за последние 10 минут">
        <template #icon><Activity class="h-5 w-5" /></template>
      </MetricCard>
      <MetricCard title="Сильные удары" :value="strongImpactCount" hint="В последних загруженных событиях">
        <template #icon><AlertTriangle class="h-5 w-5" /></template>
      </MetricCard>
      <MetricCard title="Низкая батарея" :value="lowBatteryCount" hint="Ниже 20 процентов">
        <template #icon><BatteryWarning class="h-5 w-5" /></template>
      </MetricCard>
    </div>

    <section class="panel overflow-hidden">
      <div class="flex flex-col gap-2 border-b border-white/10 p-4 md:flex-row md:items-center md:justify-between">
        <div>
          <h2 class="text-lg font-semibold text-white">Устройства</h2>
          <p class="text-sm text-slate-400">Список доступен через `/api/v1/devices`</p>
        </div>
        <StatusPill :tone="devices.length ? 'green' : 'slate'">
          {{ devices.length ? 'данные загружены' : 'пусто' }}
        </StatusPill>
      </div>

      <div v-if="loading && !devices.length" class="p-6 text-sm text-slate-400">Загрузка устройств...</div>
      <div v-else-if="!devices.length" class="p-6 text-sm text-slate-400">
        У оператора пока нет привязанных устройств. Используйте экран Claim после первичной регистрации устройства.
      </div>
      <div v-else class="overflow-x-auto">
        <table class="min-w-full">
          <thead class="table-head">
            <tr>
              <th class="px-4 py-3">Устройство</th>
              <th class="px-4 py-3">Тип</th>
              <th class="px-4 py-3">Состояние</th>
              <th class="px-4 py-3">Батарея</th>
              <th class="px-4 py-3">Последняя связь</th>
              <th class="px-4 py-3"></th>
            </tr>
          </thead>
          <tbody>
            <tr v-for="device in devices" :key="device.uuid" class="hover:bg-white/[0.03]">
              <td class="table-cell">
                <div class="font-semibold text-white">{{ device.name }}</div>
                <div class="text-xs text-slate-500">{{ shortId(device.uuid) }}</div>
              </td>
              <td class="table-cell text-slate-300">{{ device.device_type }}</td>
              <td class="table-cell">
                <StatusPill :tone="isRecentlySeen(device.last_seen) ? 'green' : 'slate'">
                  {{ device.is_authorized ? 'authorized' : 'pending' }}
                </StatusPill>
              </td>
              <td class="table-cell text-slate-300">{{ formatNumber(device.battery_level, '%') }}</td>
              <td class="table-cell text-slate-300">{{ formatDate(device.last_seen) }}</td>
              <td class="table-cell text-right">
                <NuxtLink class="btn-secondary px-3 py-1.5 text-xs" :to="`/devices/${device.uuid}`">
                  Открыть
                  <ArrowRight class="h-3.5 w-3.5" />
                </NuxtLink>
              </td>
            </tr>
          </tbody>
        </table>
      </div>
    </section>

    <section class="panel overflow-hidden">
      <div class="border-b border-white/10 p-4">
        <h2 class="text-lg font-semibold text-white">Последние события</h2>
        <p class="text-sm text-slate-400">Собрано из detail, impacts и sensor-data endpoints</p>
      </div>

      <div v-if="!recentEvents.length" class="p-6 text-sm text-slate-400">История событий пока пуста.</div>
      <div v-else class="divide-y divide-white/5">
        <NuxtLink
          v-for="event in recentEvents"
          :key="event.key"
          class="grid gap-2 px-4 py-3 transition hover:bg-white/[0.03] md:grid-cols-[160px_1fr_160px]"
          :to="`/devices/${event.deviceUuid}`"
        >
          <div class="text-sm text-slate-400">{{ formatDate(event.timestamp) }}</div>
          <div>
            <div class="font-semibold text-white">{{ event.title }}</div>
            <div class="text-sm text-slate-400">{{ event.deviceName }}</div>
          </div>
          <div class="text-sm text-slate-300 md:text-right">{{ event.value }}</div>
        </NuxtLink>
      </div>
    </section>
  </div>
</template>

<script setup lang="ts">
import {
  Activity,
  AlertTriangle,
  ArrowRight,
  BatteryWarning,
  Cpu,
  RadioTower,
  RefreshCw
} from 'lucide-vue-next'
import type { DeviceDetail, DeviceListItem } from '~/types/api'
import { formatDate, formatNumber, isRecentlySeen, shortId } from '~/utils/format'
import { getApiRequestErrorMessage } from '~/utils/apiClient'

const api = useApiClient()
const devices = ref<DeviceListItem[]>([])
const details = ref<Record<string, DeviceDetail>>({})
const loading = ref(false)
const error = ref('')

const onlineCount = computed(() => devices.value.filter((device) => isRecentlySeen(device.last_seen)).length)
const lowBatteryCount = computed(
  () => devices.value.filter((device) => Number(device.battery_level ?? 100) < 20).length
)
const strongImpactCount = computed(() =>
  Object.values(details.value).reduce((total, detail) => {
    return total + detail.recent_impacts.filter((event) => event.severity === 'strong').length
  }, 0)
)

const recentEvents = computed(() => {
  const events: Array<{
    key: string
    timestamp: string
    deviceUuid: string
    deviceName: string
    title: string
    value: string
  }> = []

  for (const detail of Object.values(details.value)) {
    for (const impact of detail.recent_impacts) {
      events.push({
        key: `impact-${impact.id}`,
        timestamp: impact.timestamp,
        deviceUuid: detail.uuid,
        deviceName: detail.name,
        title: impact.severity === 'strong' ? 'Сильный удар' : 'Легкий удар',
        value: formatNumber(impact.acceleration, ' g')
      })
    }

    for (const sensor of detail.recent_sensor_data) {
      events.push({
        key: `sensor-${sensor.id}`,
        timestamp: sensor.timestamp,
        deviceUuid: detail.uuid,
        deviceName: detail.name,
        title: 'Показания датчиков',
        value: sensor.co2_ppm ? `${sensor.co2_ppm} ppm CO2` : formatNumber(sensor.temperature, ' °C')
      })
    }
  }

  return events
    .sort((left, right) => new Date(right.timestamp).getTime() - new Date(left.timestamp).getTime())
    .slice(0, 12)
})

async function load(): Promise<void> {
  loading.value = true
  error.value = ''

  try {
    devices.value = await api.request<DeviceListItem[]>('/devices')
    const detailResults = await Promise.allSettled(
      devices.value.slice(0, 8).map((device) => api.request<DeviceDetail>(`/devices/${device.uuid}`))
    )

    const nextDetails: Record<string, DeviceDetail> = {}
    detailResults.forEach((result) => {
      if (result.status === 'fulfilled') {
        nextDetails[result.value.uuid] = result.value
      }
    })
    details.value = nextDetails
  } catch (caught) {
    error.value = getApiRequestErrorMessage(
      caught,
      'Не удалось загрузить dashboard. Проверьте backend и авторизацию.'
    )
  } finally {
    loading.value = false
  }
}

onMounted(() => {
  void load()
})
</script>
