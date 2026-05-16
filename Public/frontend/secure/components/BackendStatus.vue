<template>
  <div class="flex flex-wrap items-center gap-2">
    <StatusPill :tone="rootTone">
      API: {{ rootText }}
    </StatusPill>
    <StatusPill :tone="healthTone">
      DB: {{ healthText }}
    </StatusPill>
    <button class="btn-secondary px-3 py-1.5 text-xs" type="button" :disabled="loading" @click="load">
      <RefreshCw class="h-3.5 w-3.5" :class="{ 'animate-spin': loading }" />
      Обновить
    </button>
  </div>
</template>

<script setup lang="ts">
import { RefreshCw } from 'lucide-vue-next'
import type { HealthPayload } from '~/types/api'

const api = useApiClient()
const loading = ref(false)
const rootText = ref('проверка')
const healthText = ref('проверка')
const rootTone = ref<'green' | 'red' | 'yellow' | 'slate'>('slate')
const healthTone = ref<'green' | 'red' | 'yellow' | 'slate'>('slate')

async function load(): Promise<void> {
  loading.value = true
  const [rootResult, healthResult] = await Promise.allSettled([
    api.request<HealthPayload>('/', { base: 'backend', auth: false }),
    api.request<HealthPayload>('/health', { base: 'backend', auth: false })
  ])

  if (rootResult.status === 'fulfilled') {
    rootText.value = `${rootResult.value.service} ${rootResult.value.version}`
    rootTone.value = 'green'
  } else {
    rootText.value = 'недоступен'
    rootTone.value = 'red'
  }

  if (healthResult.status === 'fulfilled') {
    healthText.value = healthResult.value.service
    healthTone.value = 'green'
  } else {
    healthText.value = 'ошибка'
    healthTone.value = 'yellow'
  }

  loading.value = false
}

onMounted(() => {
  void load()
})
</script>
