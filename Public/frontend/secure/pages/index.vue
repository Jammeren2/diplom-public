<template>
  <div class="space-y-6">
    <div class="flex flex-col gap-4 xl:flex-row xl:items-end xl:justify-between">
      <div>
        <p class="label">Операторский центр</p>
        <h1 class="mt-1 text-3xl font-semibold text-white">Dashboard устройств</h1>
        <p class="mt-2 text-sm text-slate-400">Мониторинг состояния, тревог и последней телеметрии.</p>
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
      <MetricCard title="Устройства" :value="devices.length" :hint="`${filteredDevices.length} после фильтра`">
        <template #icon><Cpu class="h-5 w-5" /></template>
      </MetricCard>
      <MetricCard title="Онлайн" :value="onlineCount" hint="last_seen за последние 10 минут">
        <template #icon><Activity class="h-5 w-5" /></template>
      </MetricCard>
      <MetricCard title="Сильные удары" :value="strongImpactCount" hint="в последних загруженных событиях">
        <template #icon><AlertTriangle class="h-5 w-5" /></template>
      </MetricCard>
      <MetricCard title="Низкая батарея" :value="lowBatteryCount" :hint="`ниже ${LOW_BATTERY_VOLTAGE} В`">
        <template #icon><BatteryWarning class="h-5 w-5" /></template>
      </MetricCard>
    </div>

    <section class="panel p-4">
      <div class="grid gap-3 lg:grid-cols-[1fr_180px_180px_auto]">
        <label class="space-y-2">
          <span class="label">Поиск</span>
          <div class="relative">
            <Search class="pointer-events-none absolute left-3 top-1/2 h-4 w-4 -translate-y-1/2 text-slate-500" />
            <input v-model.trim="searchTerm" class="field pl-9" placeholder="Имя, UUID или тип" type="search" />
          </div>
        </label>
        <label class="space-y-2">
          <span class="label">Статус</span>
          <select v-model="statusFilter" class="field">
            <option value="all">Все</option>
            <option value="online">Онлайн</option>
            <option value="offline">Оффлайн</option>
            <option value="pending">Ожидают claim</option>
          </select>
        </label>
        <label class="space-y-2">
          <span class="label">Тип</span>
          <select v-model="typeFilter" class="field">
            <option value="all">Все типы</option>
            <option v-for="type in deviceTypes" :key="type" :value="type">{{ type }}</option>
          </select>
        </label>
        <button class="btn-secondary self-end" type="button" @click="clearFilters">
          <SlidersHorizontal class="h-4 w-4" />
          Сброс
        </button>
      </div>
    </section>

    <div class="grid gap-6 xl:grid-cols-[1.4fr_0.6fr]">
      <section class="panel overflow-hidden">
        <div class="flex flex-col gap-2 border-b border-white/10 p-4 md:flex-row md:items-center md:justify-between">
          <div>
            <p class="label">Устройства</p>
            <h2 class="mt-1 text-xl font-semibold text-white">Список под наблюдением</h2>
          </div>
          <StatusPill :tone="filteredDevices.length ? 'green' : 'slate'">
            {{ filteredDevices.length ? 'данные загружены' : 'пусто' }}
          </StatusPill>
        </div>

        <div v-if="loading && !devices.length" class="p-6 text-sm text-slate-400">Загрузка устройств...</div>
        <div v-else-if="!devices.length" class="p-6 text-sm text-slate-400">
          У оператора пока нет привязанных устройств. Используйте экран Claim после первичной регистрации устройства.
        </div>
        <div v-else-if="!filteredDevices.length" class="p-6 text-sm text-slate-400">
          По текущим фильтрам устройств нет.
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
              <tr v-for="device in filteredDevices" :key="device.uuid" class="hover:bg-white/[0.03]">
                <td class="table-cell">
                  <div class="font-semibold text-white">{{ device.name }}</div>
                  <div class="text-xs text-slate-500">{{ shortId(device.uuid) }}</div>
                  <div class="mt-1 text-xs" :class="isOwnDevice(device) ? 'text-brand' : 'text-amber-100'">
                    {{ ownershipLabel(device) }}
                  </div>
                </td>
                <td class="table-cell text-slate-300">{{ device.device_type }}</td>
                <td class="table-cell">
                  <StatusPill :tone="statusTone(device)">
                    {{ statusLabel(device) }}
                  </StatusPill>
                </td>
                <td class="table-cell text-slate-300">{{ formatNumber(device.battery_level, ' V') }}</td>
                <td class="table-cell text-slate-300">{{ formatDate(device.last_seen) }}</td>
                <td class="table-cell text-right">
                  <div class="flex flex-wrap justify-end gap-2">
                    <NuxtLink class="btn-secondary px-3 py-1.5 text-xs" :to="`/devices/${device.uuid}`">
                      Открыть
                      <ArrowRight class="h-3.5 w-3.5" />
                    </NuxtLink>
                    <button
                      v-if="isOwnDevice(device)"
                      class="btn-danger px-3 py-1.5 text-xs"
                      type="button"
                      :disabled="deletingUuid === device.uuid"
                      @click="deleteDevice(device)"
                    >
                      <Trash2 class="h-3.5 w-3.5" />
                      Удалить
                    </button>
                  </div>
                </td>
              </tr>
            </tbody>
          </table>
        </div>
      </section>

      <section class="panel overflow-hidden">
        <div class="border-b border-white/10 p-4">
          <p class="label">Внимание</p>
          <h2 class="mt-1 text-xl font-semibold text-white">Операторские тревоги</h2>
        </div>
        <div v-if="!attentionItems.length" class="p-6 text-sm text-slate-400">Активных тревог нет.</div>
        <div v-else class="divide-y divide-white/5">
          <NuxtLink
            v-for="item in attentionItems"
            :key="item.key"
            class="block px-4 py-3 transition hover:bg-white/[0.03]"
            :to="`/devices/${item.deviceUuid}`"
          >
            <div class="flex items-center justify-between gap-3">
              <div class="font-semibold text-white">{{ item.title }}</div>
              <StatusPill :tone="item.tone">{{ item.label }}</StatusPill>
            </div>
            <div class="mt-1 text-sm text-slate-400">{{ item.detail }}</div>
          </NuxtLink>
        </div>
      </section>
    </div>

    <section class="panel overflow-hidden">
      <div class="border-b border-white/10 p-4">
        <p class="label">История</p>
        <h2 class="mt-1 text-xl font-semibold text-white">Последние события</h2>
      </div>

      <div v-if="!recentEvents.length" class="p-6 text-sm text-slate-400">История событий пока пуста.</div>
      <div v-else class="divide-y divide-white/5">
        <NuxtLink
          v-for="event in recentEvents"
          :key="event.key"
          class="grid gap-2 px-4 py-3 transition hover:bg-white/[0.03] md:grid-cols-[180px_1fr_180px]"
          :to="`/devices/${event.deviceUuid}`"
        >
          <div class="text-sm text-slate-400">{{ formatDate(event.timestamp) }}</div>
          <div>
            <div class="font-semibold text-white">{{ event.title }}</div>
            <div class="text-sm text-slate-400">{{ event.deviceName }}</div>
          </div>
          <div class="text-sm font-semibold text-slate-200 md:text-right">{{ event.value }}</div>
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
  RefreshCw,
  Search,
  SlidersHorizontal,
  Trash2
} from 'lucide-vue-next'
import type { DeviceDetail, DeviceListItem } from '~/types/api'
import { getApiRequestErrorMessage } from '~/utils/apiClient'
import { formatDate, formatNumber, isRecentlySeen, shortId } from '~/utils/format'

type StatusFilter = 'all' | 'online' | 'offline' | 'pending'

const api = useApiClient()
const devices = ref<DeviceListItem[]>([])
const details = ref<Record<string, DeviceDetail>>({})
const loading = ref(false)
const error = ref('')
const searchTerm = ref('')
const statusFilter = ref<StatusFilter>('all')
const typeFilter = ref('all')
const deletingUuid = ref<string | null>(null)
const LOW_BATTERY_VOLTAGE = 3.5
const DASHBOARD_POLL_MS = 10_000

const deviceTypes = computed(() => Array.from(new Set(devices.value.map((device) => device.device_type))).sort())
const onlineCount = computed(() => devices.value.filter((device) => isRecentlySeen(device.last_seen)).length)
const lowBatteryCount = computed(() => devices.value.filter((device) => isLowBattery(device)).length)
const strongImpactCount = computed(() =>
  Object.values(details.value).reduce((total, detail) => {
    return total + detail.recent_impacts.filter((event) => event.severity === 'strong').length
  }, 0)
)

const filteredDevices = computed(() => {
  const query = searchTerm.value.toLowerCase()
  return devices.value.filter((device) => {
    const matchesSearch =
      !query ||
      device.name.toLowerCase().includes(query) ||
      device.uuid.toLowerCase().includes(query) ||
      device.device_type.toLowerCase().includes(query)
    const matchesType = typeFilter.value === 'all' || device.device_type === typeFilter.value
    const matchesStatus =
      statusFilter.value === 'all' ||
      (statusFilter.value === 'online' && isRecentlySeen(device.last_seen)) ||
      (statusFilter.value === 'offline' && device.is_authorized && !isRecentlySeen(device.last_seen)) ||
      (statusFilter.value === 'pending' && !device.is_authorized)

    return matchesSearch && matchesType && matchesStatus
  })
})

const attentionItems = computed(() => {
  const items: Array<{ key: string; deviceUuid: string; title: string; detail: string; label: string; tone: 'red' | 'yellow' | 'slate' }> = []
  for (const device of devices.value) {
    const detail = details.value[device.uuid]
    if (!device.is_authorized) {
      items.push({
        key: `pending-${device.uuid}`,
        deviceUuid: device.uuid,
        title: device.name,
        detail: 'Устройство ожидает привязки или подтверждения.',
        label: 'pending',
        tone: 'yellow'
      })
    }
    if (device.is_authorized && !isRecentlySeen(device.last_seen)) {
      items.push({
        key: `offline-${device.uuid}`,
        deviceUuid: device.uuid,
        title: device.name,
        detail: `Последняя связь: ${formatDate(device.last_seen)}`,
        label: 'offline',
        tone: 'slate'
      })
    }
    if (isLowBattery(device)) {
      items.push({
        key: `battery-${device.uuid}`,
        deviceUuid: device.uuid,
        title: device.name,
        detail: `Батарея: ${formatNumber(device.battery_level, ' V')}`,
        label: 'battery',
        tone: 'yellow'
      })
    }
    const strongImpact = detail?.recent_impacts.find((event) => event.severity === 'strong')
    if (strongImpact) {
      items.push({
        key: `impact-${device.uuid}-${strongImpact.id}`,
        deviceUuid: device.uuid,
        title: device.name,
        detail: `Сильный удар ${formatDate(strongImpact.timestamp)}`,
        label: 'impact',
        tone: 'red'
      })
    }
  }
  return items.slice(0, 10)
})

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

async function fetchData(silent = false): Promise<void> {
  if (!silent) {
    loading.value = true
    error.value = ''
  }

  try {
    const nextDevices = await api.request<DeviceListItem[]>('/devices')
    const detailResults = await Promise.allSettled(
      nextDevices.slice(0, 12).map((device) => api.request<DeviceDetail>(`/devices/${device.uuid}`))
    )

    const nextDetails: Record<string, DeviceDetail> = {}
    detailResults.forEach((result) => {
      if (result.status === 'fulfilled') {
        nextDetails[result.value.uuid] = result.value
      }
    })
    devices.value = nextDevices
    details.value = nextDetails
  } catch (caught) {
    // Silent background polls keep the last good data instead of flashing an error.
    if (!silent) {
      error.value = getApiRequestErrorMessage(
        caught,
        'Не удалось загрузить dashboard. Проверьте backend и авторизацию.'
      )
    }
  } finally {
    if (!silent) {
      loading.value = false
    }
  }
}

function load(): Promise<void> {
  return fetchData(false)
}

function clearFilters(): void {
  searchTerm.value = ''
  statusFilter.value = 'all'
  typeFilter.value = 'all'
}

function statusTone(device: DeviceListItem): 'green' | 'yellow' | 'slate' {
  if (!device.is_authorized) {
    return 'yellow'
  }
  return isRecentlySeen(device.last_seen) ? 'green' : 'slate'
}

function statusLabel(device: DeviceListItem): string {
  if (!device.is_authorized) {
    return 'pending'
  }
  return isRecentlySeen(device.last_seen) ? 'online' : 'offline'
}

function isOwnDevice(device: DeviceListItem): boolean {
  return device.access_level === 'owner'
}

function ownershipLabel(device: DeviceListItem): string {
  return isOwnDevice(device) ? 'ваше устройство' : `владелец: ${device.owner_username ?? 'не указан'}`
}

function isLowBattery(device: DeviceListItem): boolean {
  const voltage = Number(device.battery_level)
  return Number.isFinite(voltage) && voltage < LOW_BATTERY_VOLTAGE
}

async function deleteDevice(device: DeviceListItem): Promise<void> {
  if (!window.confirm(`Удалить устройство "${device.name}"?`)) {
    return
  }

  deletingUuid.value = device.uuid
  error.value = ''
  try {
    await api.request(`/devices/${device.uuid}`, { method: 'DELETE' })
    devices.value = devices.value.filter((item) => item.uuid !== device.uuid)
    const nextDetails = { ...details.value }
    delete nextDetails[device.uuid]
    details.value = nextDetails
  } catch (caught) {
    error.value = getApiRequestErrorMessage(caught, 'Не удалось удалить устройство.')
  } finally {
    deletingUuid.value = null
  }
}

const notifications = useUserNotifications()

// Instant refresh when an impact arrives over the websocket, plus a steady silent
// poll so heartbeats, battery and last-seen stay live without manual refresh.
watch(notifications.lastEvent, (event) => {
  if (event) {
    void fetchData(true)
  }
})

usePolling(() => fetchData(true), DASHBOARD_POLL_MS)

onMounted(() => {
  void load()
})
</script>
