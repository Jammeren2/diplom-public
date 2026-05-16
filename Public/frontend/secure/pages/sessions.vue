<template>
  <div class="space-y-6">
    <div class="flex flex-col gap-4 md:flex-row md:items-end md:justify-between">
      <div>
        <p class="label">Безопасность</p>
        <h1 class="mt-1 text-3xl font-semibold text-white">Сессии пользователя</h1>
      </div>
      <div class="flex flex-wrap gap-3">
        <button class="btn-secondary" type="button" :disabled="loading" @click="load">
          <RefreshCw class="h-4 w-4" :class="{ 'animate-spin': loading }" />
          Обновить
        </button>
        <button class="btn-danger" type="button" :disabled="loading || !currentSessionUuid" @click="revokeOthers">
          <ShieldX class="h-4 w-4" />
          Завершить остальные
        </button>
      </div>
    </div>

    <div v-if="error" class="rounded-md border border-red-400/30 bg-red-500/10 px-4 py-3 text-sm text-red-100">
      {{ error }}
    </div>

    <section class="panel overflow-hidden">
      <div class="border-b border-white/10 p-4">
        <h2 class="text-lg font-semibold text-white">Активные refresh-сессии</h2>
        <p class="text-sm text-slate-400">Данные из `/api/v1/auth/sessions`</p>
      </div>

      <div v-if="loading && !sessions.length" class="p-6 text-sm text-slate-400">Загрузка сессий...</div>
      <div v-else-if="!sessions.length" class="p-6 text-sm text-slate-400">Сессии не найдены.</div>
      <div v-else class="overflow-x-auto">
        <table class="min-w-full">
          <thead class="table-head">
            <tr>
              <th class="px-4 py-3">UUID</th>
              <th class="px-4 py-3">Создана</th>
              <th class="px-4 py-3">Истекает</th>
              <th class="px-4 py-3">Статус</th>
              <th class="px-4 py-3"></th>
            </tr>
          </thead>
          <tbody>
            <tr v-for="sessionItem in sessions" :key="sessionItem.uuid" class="hover:bg-white/[0.03]">
              <td class="table-cell font-mono text-xs text-slate-300">{{ sessionItem.uuid }}</td>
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
import { RefreshCw, ShieldX, Trash2 } from 'lucide-vue-next'
import type { UserSessionRead } from '~/types/api'
import { getApiRequestErrorMessage } from '~/utils/apiClient'
import { formatDate } from '~/utils/format'

const api = useApiClient()
const auth = useAuth()
const sessions = ref<UserSessionRead[]>([])
const loading = ref(false)
const error = ref('')

const currentSessionUuid = computed(() => auth.session.value?.sessionUuid ?? '')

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
  loading.value = true
  error.value = ''
  try {
    await api.request(`/auth/sessions/${sessionUuid}`, {
      method: 'DELETE'
    })

    if (sessionUuid === currentSessionUuid.value) {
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

onMounted(() => {
  void load()
})
</script>
