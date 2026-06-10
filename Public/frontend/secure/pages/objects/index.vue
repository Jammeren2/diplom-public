<template>
  <div class="space-y-6">
    <div class="flex flex-col gap-4 xl:flex-row xl:items-end xl:justify-between">
      <div>
        <p class="label">Топология</p>
        <h1 class="mt-1 text-3xl font-semibold text-white">Объекты и помещения</h1>
        <p class="mt-2 text-sm text-slate-400">
          Создавайте объекты, добавляйте помещения и расставляйте устройства на плане. Тревоги покажут, где и какое устройство сработало.
        </p>
      </div>
      <button class="btn-primary" type="button" :disabled="loading" @click="load">
        <RefreshCw class="h-4 w-4" :class="{ 'animate-spin': loading }" />
        Обновить
      </button>
    </div>

    <div v-if="error" class="rounded-md border border-red-400/30 bg-red-500/10 px-4 py-3 text-sm text-red-100">
      {{ error }}
    </div>

    <section class="panel p-5">
      <p class="label">Новый объект</p>
      <form class="mt-3 grid gap-3 md:grid-cols-[minmax(200px,1fr)_minmax(200px,1.4fr)_auto]" @submit.prevent="createObject">
        <input v-model.trim="newName" class="field" placeholder="Название (напр. Дом)" required type="text" />
        <input v-model.trim="newDescription" class="field" placeholder="Описание (необязательно)" type="text" />
        <button class="btn-primary self-stretch" type="submit" :disabled="creating || !newName">
          <Plus class="h-4 w-4" />
          Создать
        </button>
      </form>
    </section>

    <div v-if="loading && !objects.length" class="panel p-6 text-sm text-slate-400">Загрузка объектов...</div>
    <div v-else-if="!objects.length" class="panel p-6 text-sm text-slate-400">
      Объектов пока нет. Создайте первый объект выше.
    </div>
    <div v-else class="grid gap-4 md:grid-cols-2 xl:grid-cols-3">
      <NuxtLink
        v-for="object in objects"
        :key="object.uuid"
        class="panel block p-5 transition hover:border-brand/30 hover:bg-white/[0.03]"
        :to="`/objects/${object.uuid}`"
      >
        <div class="flex items-start justify-between gap-3">
          <div class="min-w-0">
            <h2 class="truncate text-lg font-semibold text-white">{{ object.name }}</h2>
            <p v-if="object.description" class="mt-1 line-clamp-2 text-sm text-slate-400">{{ object.description }}</p>
          </div>
          <StatusPill :tone="object.is_owner ? 'green' : 'purple'">
            {{ object.is_owner ? 'владелец' : `от ${object.owner_username ?? '—'}` }}
          </StatusPill>
        </div>
        <div class="mt-4 flex flex-wrap gap-4 text-sm text-slate-300">
          <span class="inline-flex items-center gap-1.5"><DoorOpen class="h-4 w-4 text-slate-500" />{{ object.room_count }} помещ.</span>
          <span class="inline-flex items-center gap-1.5"><Cpu class="h-4 w-4 text-slate-500" />{{ object.device_count }} устр.</span>
        </div>
      </NuxtLink>
    </div>
  </div>
</template>

<script setup lang="ts">
import { Cpu, DoorOpen, Plus, RefreshCw } from 'lucide-vue-next'
import type { ObjectListItem } from '~/types/api'
import { getApiRequestErrorMessage } from '~/utils/apiClient'

const api = useApiClient()
const objects = ref<ObjectListItem[]>([])
const loading = ref(false)
const creating = ref(false)
const error = ref('')
const newName = ref('')
const newDescription = ref('')

async function load(silent = false): Promise<void> {
  if (!silent) {
    loading.value = true
    error.value = ''
  }
  try {
    objects.value = await api.request<ObjectListItem[]>('/objects')
  } catch (caught) {
    if (!silent) {
      error.value = getApiRequestErrorMessage(caught, 'Не удалось загрузить объекты.')
    }
  } finally {
    if (!silent) {
      loading.value = false
    }
  }
}

async function createObject(): Promise<void> {
  if (!newName.value) {
    return
  }
  creating.value = true
  error.value = ''
  try {
    const created = await api.request<ObjectListItem>('/objects', {
      method: 'POST',
      body: { name: newName.value, description: newDescription.value || null }
    })
    newName.value = ''
    newDescription.value = ''
    await navigateTo(`/objects/${created.uuid}`)
  } catch (caught) {
    error.value = getApiRequestErrorMessage(caught, 'Не удалось создать объект.')
  } finally {
    creating.value = false
  }
}

usePolling(() => load(true), 15_000)

onMounted(() => {
  void load()
})
</script>
