<template>
  <div class="space-y-6">
    <div class="flex flex-col gap-4 md:flex-row md:items-end md:justify-between">
      <div>
        <NuxtLink class="inline-flex items-center gap-2 text-sm text-slate-400 hover:text-white" to="/">
          <ArrowLeft class="h-4 w-4" />
          К dashboard
        </NuxtLink>
        <h1 class="mt-3 text-3xl font-semibold text-white">
          {{ detail?.name ?? 'Устройство' }}
        </h1>
        <p class="mt-1 text-sm text-slate-400">{{ deviceUuid }}</p>
      </div>
      <div class="flex flex-wrap gap-3">
        <StatusPill v-if="detail" :tone="isRecentlySeen(detail.last_seen) ? 'green' : 'slate'">
          {{ isRecentlySeen(detail.last_seen) ? 'онлайн' : 'нет свежей связи' }}
        </StatusPill>
        <button class="btn-primary" type="button" :disabled="loading" @click="loadAll">
          <RefreshCw class="h-4 w-4" :class="{ 'animate-spin': loading }" />
          Обновить
        </button>
      </div>
    </div>

    <div v-if="error" class="rounded-md border border-red-400/30 bg-red-500/10 px-4 py-3 text-sm text-red-100">
      {{ error }}
    </div>

    <div class="flex flex-wrap gap-2 border-b border-white/10">
      <button
        v-for="tab in tabs"
        :key="tab.key"
        class="-mb-px rounded-t-md border border-transparent px-4 py-2 text-sm font-semibold transition"
        :class="activeTab === tab.key ? 'border-white/10 border-b-ink bg-ink text-brand' : 'text-slate-400 hover:text-white'"
        type="button"
        @click="activeTab = tab.key"
      >
        {{ tab.label }}
      </button>
    </div>

    <section v-if="loading && !detail" class="panel p-6 text-sm text-slate-400">Загрузка устройства...</section>

    <section v-else-if="detail && activeTab === 'overview'" class="space-y-6">
      <div class="grid gap-4 md:grid-cols-2 xl:grid-cols-4">
        <MetricCard title="Тип" :value="detail.device_type" :hint="detail.access_level">
          <template #icon><Cpu class="h-5 w-5" /></template>
        </MetricCard>
        <MetricCard title="Батарея" :value="formatNumber(detail.battery_level, '%')" hint="Последнее значение">
          <template #icon><Battery class="h-5 w-5" /></template>
        </MetricCard>
        <MetricCard title="Удары" :value="impacts.length" hint="Загруженная история">
          <template #icon><ShieldAlert class="h-5 w-5" /></template>
        </MetricCard>
        <MetricCard title="Данные среды" :value="sensors.length" hint="Записи sensor-data">
          <template #icon><Thermometer class="h-5 w-5" /></template>
        </MetricCard>
      </div>

      <div class="grid gap-6 xl:grid-cols-2">
        <section class="panel overflow-hidden">
          <div class="border-b border-white/10 p-4">
            <h2 class="text-lg font-semibold text-white">Профиль устройства</h2>
          </div>
          <dl class="grid gap-3 p-4 text-sm">
            <div class="flex justify-between gap-4">
              <dt class="text-slate-400">Hardware hash</dt>
              <dd class="font-mono text-slate-200">{{ detail.hardware_hash }}</dd>
            </div>
            <div class="flex justify-between gap-4">
              <dt class="text-slate-400">Создано</dt>
              <dd class="text-slate-200">{{ formatDate(detail.created_at) }}</dd>
            </div>
            <div class="flex justify-between gap-4">
              <dt class="text-slate-400">Последняя связь</dt>
              <dd class="text-slate-200">{{ formatDate(detail.last_seen) }}</dd>
            </div>
            <div class="flex justify-between gap-4">
              <dt class="text-slate-400">Авторизовано</dt>
              <dd>
                <StatusPill :tone="detail.is_authorized ? 'green' : 'yellow'">
                  {{ detail.is_authorized ? 'да' : 'ожидает' }}
                </StatusPill>
              </dd>
            </div>
          </dl>
        </section>

        <section class="panel overflow-hidden">
          <div class="border-b border-white/10 p-4">
            <h2 class="text-lg font-semibold text-white">Последний status payload</h2>
          </div>
          <PayloadBlock :value="detail.last_status_payload" />
        </section>
      </div>
    </section>

    <section v-else-if="detail && activeTab === 'config'" class="grid gap-6 xl:grid-cols-[1fr_420px]">
      <section class="panel p-5">
        <div class="mb-5">
          <h2 class="text-lg font-semibold text-white">Конфигурация</h2>
          <p class="text-sm text-slate-400">GET/PUT `/devices/{uuid}/config`</p>
        </div>
        <DeviceConfigForm
          :configuration="config?.configuration ?? detail.configuration"
          :device-type="detail.device_type"
          :loading="savingConfig"
          @save="saveConfig"
        />
      </section>

      <section class="panel overflow-hidden">
        <div class="border-b border-white/10 p-4">
          <h2 class="text-lg font-semibold text-white">Текущие значения</h2>
        </div>
        <PayloadBlock :value="config ?? detail.configuration" />
      </section>
    </section>

    <section v-else-if="activeTab === 'impacts'" class="panel overflow-hidden">
      <div class="flex flex-col gap-3 border-b border-white/10 p-4 md:flex-row md:items-center md:justify-between">
        <div>
          <h2 class="text-lg font-semibold text-white">История ударов</h2>
          <p class="text-sm text-slate-400">GET `/devices/{uuid}/impacts?limit={{ impactLimit }}`</p>
        </div>
        <label class="flex items-center gap-2 text-sm text-slate-400">
          limit
          <input v-model.number="impactLimit" class="field w-24" max="200" min="1" type="number" @change="loadImpacts" />
        </label>
      </div>

      <div v-if="!impacts.length" class="p-6 text-sm text-slate-400">События ударов не найдены.</div>
      <div v-else class="overflow-x-auto">
        <table class="min-w-full">
          <thead class="table-head">
            <tr>
              <th class="px-4 py-3">Время</th>
              <th class="px-4 py-3">Уровень</th>
              <th class="px-4 py-3">Ускорение</th>
              <th class="px-4 py-3">Vbat</th>
              <th class="px-4 py-3">Payload</th>
            </tr>
          </thead>
          <tbody>
            <tr v-for="event in impacts" :key="event.id" class="hover:bg-white/[0.03]">
              <td class="table-cell text-slate-300">{{ formatDate(event.timestamp) }}</td>
              <td class="table-cell">
                <StatusPill :tone="event.severity === 'strong' ? 'red' : 'yellow'">
                  {{ event.severity }}
                </StatusPill>
              </td>
              <td class="table-cell text-slate-300">{{ formatNumber(event.acceleration, ' g') }}</td>
              <td class="table-cell text-slate-300">{{ formatNumber(event.vbat, ' V') }}</td>
              <td class="table-cell">
                <details>
                  <summary class="cursor-pointer text-brand">JSON</summary>
                  <PayloadBlock class="mt-2" :value="event.payload" />
                </details>
              </td>
            </tr>
          </tbody>
        </table>
      </div>
    </section>

    <section v-else-if="activeTab === 'sensors'" class="panel overflow-hidden">
      <div class="flex flex-col gap-3 border-b border-white/10 p-4 md:flex-row md:items-center md:justify-between">
        <div>
          <h2 class="text-lg font-semibold text-white">История датчиков</h2>
          <p class="text-sm text-slate-400">GET `/devices/{uuid}/sensor-data?limit={{ sensorLimit }}`</p>
        </div>
        <label class="flex items-center gap-2 text-sm text-slate-400">
          limit
          <input v-model.number="sensorLimit" class="field w-24" max="200" min="1" type="number" @change="loadSensors" />
        </label>
      </div>

      <div v-if="!sensors.length" class="p-6 text-sm text-slate-400">Показания датчиков не найдены.</div>
      <div v-else class="overflow-x-auto">
        <table class="min-w-full">
          <thead class="table-head">
            <tr>
              <th class="px-4 py-3">Время</th>
              <th class="px-4 py-3">Temp</th>
              <th class="px-4 py-3">Humidity</th>
              <th class="px-4 py-3">Pressure</th>
              <th class="px-4 py-3">CO2</th>
              <th class="px-4 py-3">RSSI</th>
              <th class="px-4 py-3">Payload</th>
            </tr>
          </thead>
          <tbody>
            <tr v-for="row in sensors" :key="row.id" class="hover:bg-white/[0.03]">
              <td class="table-cell text-slate-300">{{ formatDate(row.timestamp) }}</td>
              <td class="table-cell text-slate-300">{{ formatNumber(row.temperature, ' °C') }}</td>
              <td class="table-cell text-slate-300">{{ formatNumber(row.humidity, '%') }}</td>
              <td class="table-cell text-slate-300">{{ formatNumber(row.pressure, ' hPa') }}</td>
              <td class="table-cell text-slate-300">{{ row.co2_ppm ?? 'нет данных' }}</td>
              <td class="table-cell text-slate-300">{{ row.rssi ?? 'нет данных' }}</td>
              <td class="table-cell">
                <details>
                  <summary class="cursor-pointer text-brand">JSON</summary>
                  <PayloadBlock class="mt-2" :value="row.payload" />
                </details>
              </td>
            </tr>
          </tbody>
        </table>
      </div>
    </section>

    <section v-else-if="detail && activeTab === 'raw'" class="grid gap-6 xl:grid-cols-2">
      <section class="panel overflow-hidden">
        <div class="border-b border-white/10 p-4">
          <h2 class="text-lg font-semibold text-white">Registration payload</h2>
        </div>
        <PayloadBlock :value="detail.registration_payload" />
      </section>
      <section class="panel overflow-hidden">
        <div class="border-b border-white/10 p-4">
          <h2 class="text-lg font-semibold text-white">Device detail</h2>
        </div>
        <PayloadBlock :value="detail" />
      </section>
    </section>
  </div>
</template>

<script setup lang="ts">
import {
  ArrowLeft,
  Battery,
  Cpu,
  RefreshCw,
  ShieldAlert,
  Thermometer
} from 'lucide-vue-next'
import type {
  DeviceConfigResponse,
  DeviceDetail,
  ImpactEventRead,
  JsonObject,
  SensorDataRead
} from '~/types/api'
import { getApiRequestErrorMessage } from '~/utils/apiClient'
import { formatDate, formatNumber, isRecentlySeen } from '~/utils/format'

type TabKey = 'overview' | 'config' | 'impacts' | 'sensors' | 'raw'

const route = useRoute()
const api = useApiClient()
const deviceUuid = computed(() => String(route.params.uuid))
const detail = ref<DeviceDetail | null>(null)
const config = ref<DeviceConfigResponse | null>(null)
const impacts = ref<ImpactEventRead[]>([])
const sensors = ref<SensorDataRead[]>([])
const activeTab = ref<TabKey>('overview')
const loading = ref(false)
const savingConfig = ref(false)
const error = ref('')
const impactLimit = ref(50)
const sensorLimit = ref(50)

const tabs: Array<{ key: TabKey; label: string }> = [
  { key: 'overview', label: 'Обзор' },
  { key: 'config', label: 'Конфигурация' },
  { key: 'impacts', label: 'Удары' },
  { key: 'sensors', label: 'Датчики' },
  { key: 'raw', label: 'Raw payload' }
]

async function loadAll(): Promise<void> {
  loading.value = true
  error.value = ''
  try {
    const [detailPayload, configPayload, impactPayload, sensorPayload] = await Promise.all([
      api.request<DeviceDetail>(`/devices/${deviceUuid.value}`),
      api.request<DeviceConfigResponse>(`/devices/${deviceUuid.value}/config`),
      api.request<ImpactEventRead[]>(`/devices/${deviceUuid.value}/impacts`, {
        query: { limit: impactLimit.value }
      }),
      api.request<SensorDataRead[]>(`/devices/${deviceUuid.value}/sensor-data`, {
        query: { limit: sensorLimit.value }
      })
    ])

    detail.value = detailPayload
    config.value = configPayload
    impacts.value = impactPayload
    sensors.value = sensorPayload
  } catch (caught) {
    error.value = getApiRequestErrorMessage(
      caught,
      'Не удалось загрузить устройство. Проверьте доступ и UUID.'
    )
  } finally {
    loading.value = false
  }
}

async function loadImpacts(): Promise<void> {
  impacts.value = await api.request<ImpactEventRead[]>(`/devices/${deviceUuid.value}/impacts`, {
    query: { limit: impactLimit.value }
  })
}

async function loadSensors(): Promise<void> {
  sensors.value = await api.request<SensorDataRead[]>(`/devices/${deviceUuid.value}/sensor-data`, {
    query: { limit: sensorLimit.value }
  })
}

async function saveConfig(payload: JsonObject): Promise<void> {
  savingConfig.value = true
  error.value = ''
  try {
    config.value = await api.request<DeviceConfigResponse>(`/devices/${deviceUuid.value}/config`, {
      method: 'PUT',
      body: payload
    })
    if (detail.value) {
      detail.value = {
        ...detail.value,
        configuration: config.value.configuration
      }
    }
  } catch (caught) {
    error.value = getApiRequestErrorMessage(caught, 'Не удалось сохранить конфигурацию.')
  } finally {
    savingConfig.value = false
  }
}

onMounted(() => {
  void loadAll()
})
</script>
