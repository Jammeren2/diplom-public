<template>
  <div class="space-y-6">
    <div class="flex flex-col gap-4 md:flex-row md:items-end md:justify-between">
      <div>
        <p class="label">Безопасность</p>
        <h1 class="mt-1 text-3xl font-semibold text-white">Сессии пользователя</h1>
        <p class="mt-2 text-sm text-slate-400">Контроль refresh-сессий и быстрый отзыв лишних устройств.</p>
      </div>
      <div class="flex flex-wrap gap-3">
        <button class="btn-secondary" type="button" :disabled="loading" @click="load">
          <RefreshCw class="h-4 w-4" :class="{ 'animate-spin': loading }" />
          Обновить
        </button>
        <button class="btn-danger" type="button" :disabled="loading || !currentSessionUuid || sessions.length <= 1" @click="revokeOthers">
          <ShieldX class="h-4 w-4" />
          Завершить остальные
        </button>
      </div>
    </div>

    <div v-if="error" class="rounded-md border border-red-400/30 bg-red-500/10 px-4 py-3 text-sm text-red-100">
      {{ error }}
    </div>

    <div class="grid gap-4 md:grid-cols-3">
      <MetricCard title="Активные" :value="sessions.length" hint="refresh-сессии">
        <template #icon><ShieldCheck class="h-5 w-5" /></template>
      </MetricCard>
      <MetricCard title="Текущая" :value="currentSessionShort" hint="этот браузер">
        <template #icon><MonitorCheck class="h-5 w-5" /></template>
      </MetricCard>
      <MetricCard title="Истекает" :value="currentSessionExpires" hint="refresh token">
        <template #icon><Clock3 class="h-5 w-5" /></template>
      </MetricCard>
    </div>

    <section class="panel overflow-hidden">
      <div class="border-b border-white/10 p-4">
        <p class="label">Доступ</p>
        <h2 class="mt-1 text-xl font-semibold text-white">Активные refresh-сессии</h2>
      </div>

      <div v-if="loading && !sessions.length" class="p-6 text-sm text-slate-400">Загрузка сессий...</div>
      <div v-else-if="!sessions.length" class="p-6 text-sm text-slate-400">Сессии не найдены.</div>
      <div v-else class="overflow-x-auto">
        <table class="min-w-full">
          <thead class="table-head">
            <tr>
              <th class="px-4 py-3">Сессия</th>
              <th class="px-4 py-3">Создана</th>
              <th class="px-4 py-3">Истекает</th>
              <th class="px-4 py-3">Статус</th>
              <th class="px-4 py-3"></th>
            </tr>
          </thead>
          <tbody>
            <tr
              v-for="sessionItem in sessions"
              :key="sessionItem.uuid"
              class="hover:bg-white/[0.03]"
              :class="{ 'bg-brand/5': sessionItem.is_current }"
            >
              <td class="table-cell">
                <div class="font-mono text-xs text-slate-300">{{ sessionItem.uuid }}</div>
                <div v-if="sessionItem.is_current" class="mt-1 text-xs text-brand">текущий браузер</div>
              </td>
              <td class="table-cell text-slate-300">{{ formatDate(sessionItem.created_at) }}</td>
              <td class="table-cell text-slate-300">{{ formatDate(sessionItem.expires_at) }}</td>
              <td class="table-cell">
                <StatusPill :tone="sessionItem.is_current ? 'green' : 'slate'">
                  {{ sessionItem.is_current ? 'текущая' : 'активная' }}
                </StatusPill>
              </td>
              <td class="table-cell text-right">
                <button class="btn-danger px-3 py-1.5 text-xs" type="button" :disabled="loading" @click="revoke(sessionItem.uuid)">
                  <Trash2 class="h-3.5 w-3.5" />
                  Отозвать
                </button>
              </td>
            </tr>
          </tbody>
        </table>
      </div>
    </section>
  </div>
</template>

<script setup lang="ts">
import { Clock3, MonitorCheck, RefreshCw, ShieldCheck, ShieldX, Trash2 } from 'lucide-vue-next'
import type { UserSessionRead } from '~/types/api'
import { getApiRequestErrorMessage } from '~/utils/apiClient'
import { formatDate, shortId } from '~/utils/format'

const api = useApiClient()
const auth = useAuth()
const sessions = ref<UserSessionRead[]>([])
const loading = ref(false)
const error = ref('')

const currentSessionUuid = computed(() => auth.session.value?.sessionUuid ?? '')
const currentSession = computed(() => sessions.value.find((item) => item.uuid === currentSessionUuid.value))
const currentSessionShort = computed(() => (currentSessionUuid.value ? shortId(currentSessionUuid.value) : 'нет данных'))
const currentSessionExpires = computed(() => formatDate(currentSession.value?.expires_at))

async function load(): Promise<void> {
  loading.value = true
  error.value = ''
  try {
    sessions.value = await api.request<UserSessionRead[]>('/auth/sessions')
  } catch (caught) {
    error.value = getApiRequestErrorMessage(caught, 'Не удалось загрузить список сессий.')
  } finally {
    loading.value = false
  }
}

async function revoke(sessionUuid: string): Promise<void> {
  const isCurrent = sessionUuid === currentSessionUuid.value
  if (!confirmAction(isCurrent ? 'Отозвать текущую сессию и выйти?' : 'Отозвать выбранную сессию?')) {
    return
  }

  loading.value = true
  error.value = ''
  try {
    await api.request(`/auth/sessions/${sessionUuid}`, {
      method: 'DELETE'
    })

    if (isCurrent) {
      auth.clearSession()
      await navigateTo('/login')
      return
    }

    await load()
  } catch (caught) {
    error.value = getApiRequestErrorMessage(caught, 'Не удалось отозвать сессию.')
  } finally {
    loading.value = false
  }
}

async function revokeOthers(): Promise<void> {
  if (!currentSessionUuid.value) {
    return
  }
  if (!confirmAction('Завершить все остальные сессии?')) {
    return
  }

  loading.value = true
  error.value = ''
  try {
    await api.request('/auth/sessions/revoke-others', {
      method: 'POST',
      body: {
        session_uuid: currentSessionUuid.value
      }
    })
    await load()
  } catch (caught) {
    error.value = getApiRequestErrorMessage(caught, 'Не удалось завершить другие сессии.')
  } finally {
    loading.value = false
  }
}

function confirmAction(message: string): boolean {
  return !process.client || window.confirm(message)
}

onMounted(() => {
  void load()
})
</script>
