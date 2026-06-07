<template>
  <div class="space-y-5">
    <div class="flex flex-wrap items-center gap-3">
      <button
        class="btn-primary flex items-center gap-2 px-5 py-2.5"
        type="button"
        :disabled="loading"
        @click="$emit('send', 'on')"
      >
        <Power class="h-4 w-4" />
        Включить
      </button>
      <button
        class="btn-secondary flex items-center gap-2 px-5 py-2.5"
        type="button"
        :disabled="loading"
        @click="$emit('send', 'off')"
      >
        <PowerOff class="h-4 w-4" />
        Выключить
      </button>
    </div>

    <div class="rounded-lg border border-white/10 bg-white/[0.02] p-4">
      <p class="label mb-3">Установить температуру</p>
      <div class="flex flex-wrap items-center gap-3">
        <div class="flex items-center gap-2">
          <button
            class="flex h-9 w-9 items-center justify-center rounded-md border border-white/10 text-slate-300 transition hover:bg-white/10"
            type="button"
            :disabled="loading || targetTemp <= 16"
            @click="targetTemp = Math.max(16, targetTemp - 1)"
          >
            <Minus class="h-4 w-4" />
          </button>
          <div class="flex h-9 w-16 items-center justify-center rounded-md border border-white/10 bg-ink text-lg font-semibold text-white">
            {{ targetTemp }}°
          </div>
          <button
            class="flex h-9 w-9 items-center justify-center rounded-md border border-white/10 text-slate-300 transition hover:bg-white/10"
            type="button"
            :disabled="loading || targetTemp >= 30"
            @click="targetTemp = Math.min(30, targetTemp + 1)"
          >
            <Plus class="h-4 w-4" />
          </button>
        </div>
        <button
          class="btn-primary flex items-center gap-2"
          type="button"
          :disabled="loading"
          @click="$emit('send', 'set_temp', targetTemp)"
        >
          <Thermometer class="h-4 w-4" />
          {{ loading ? 'Отправка...' : 'Применить' }}
        </button>
      </div>
      <p class="mt-2 text-xs text-slate-500">Диапазон: 16–30 °C</p>
    </div>
  </div>
</template>

<script setup lang="ts">
import { Minus, Plus, Power, PowerOff, Thermometer } from 'lucide-vue-next'

const props = defineProps<{
  loading?: boolean
  defaultTemp?: number
}>()

defineEmits<{
  send: [command: string, temperature?: number]
}>()

const targetTemp = ref(props.defaultTemp ?? 22)

watch(() => props.defaultTemp, (val) => {
  if (val !== undefined) targetTemp.value = val
})
</script>
