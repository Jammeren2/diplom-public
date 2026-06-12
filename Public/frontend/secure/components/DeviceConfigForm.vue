<template>
  <form class="space-y-4" @submit.prevent="submit">
    <div class="grid gap-4 md:grid-cols-2">
      <label v-for="field in fields" :key="field.key" class="space-y-2">
        <span class="label">{{ field.label }}</span>
        <span v-if="field.type === 'boolean'" class="flex h-10 items-center gap-3 rounded-md border border-white/10 bg-ink/80 px-3">
          <input
            v-model="form[field.key]"
            class="h-4 w-4 rounded border-white/20 bg-ink text-brand focus:ring-brand/30"
            type="checkbox"
          />
          <span class="text-sm text-slate-300">{{ field.description }}</span>
        </span>
        <input
          v-else
          v-model="form[field.key]"
          class="field"
          :min="field.min"
          :max="field.max"
          :step="field.step"
          :placeholder="field.placeholder"
          type="number"
        />
      </label>
    </div>

    <div v-if="error" class="rounded-md border border-red-400/30 bg-red-500/10 px-3 py-2 text-sm text-red-100">
      {{ error }}
    </div>

    <div class="flex flex-wrap items-center gap-3">
      <button class="btn-primary" type="submit" :disabled="loading">
        <Save class="h-4 w-4" />
        Сохранить конфигурацию
      </button>
      <button class="btn-secondary" type="button" :disabled="loading" @click="reset">
        <RotateCcw class="h-4 w-4" />
        Сбросить форму
      </button>
    </div>
  </form>
</template>

<script setup lang="ts">
import { RotateCcw, Save } from 'lucide-vue-next'
import type { JsonObject } from '~/types/api'
import { buildConfigPayload, getConfigFields } from '~/utils/configPayload'

const props = defineProps<{
  deviceType: string
  configuration: JsonObject
  loading?: boolean
}>()

const emit = defineEmits<{
  save: [payload: JsonObject]
}>()

const error = ref('')
const fields = computed(() => getConfigFields(props.deviceType))
const form = reactive<Record<string, unknown>>({})

watch(
  () => props.configuration,
  () => reset(),
  { immediate: true, deep: true }
)

function reset(): void {
  for (const key of Object.keys(form)) {
    delete form[key]
  }

  for (const field of fields.value) {
    form[field.key] = props.configuration?.[field.key] ?? (field.type === 'boolean' ? field.defaultValue ?? false : '')
  }
  error.value = ''
}

function submit(): void {
  const payload = buildConfigPayload(props.deviceType, form)
  if (!Object.keys(payload).length) {
    error.value = 'Заполните хотя бы одно поле конфигурации'
    return
  }

  error.value = ''
  emit('save', payload)
}
</script>
