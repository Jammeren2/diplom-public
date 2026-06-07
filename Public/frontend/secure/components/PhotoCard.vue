<template>
  <div class="rounded-lg border border-white/10 bg-white/[0.03] p-4 transition hover:bg-white/[0.06]">
    <div class="flex items-start justify-between gap-2">
      <div class="space-y-1">
        <div class="flex items-center gap-2">
          <Camera class="h-4 w-4 text-slate-400 shrink-0" />
          <span class="text-sm font-semibold text-white capitalize">{{ triggerLabel }}</span>
          <span v-if="photo.stored_on_sd" class="rounded border border-white/10 bg-white/[0.04] px-1.5 py-0.5 text-xs text-slate-400">SD</span>
        </div>
        <p class="text-xs text-slate-400">{{ formatDate(photo.timestamp) }}</p>
      </div>
      <button
        class="btn-secondary shrink-0 px-3 py-1.5 text-xs"
        type="button"
        :disabled="loading"
        @click="$emit('view')"
      >
        <Loader2 v-if="loading" class="h-3.5 w-3.5 animate-spin" />
        <Eye v-else class="h-3.5 w-3.5" />
        {{ loading ? 'Загрузка...' : 'Открыть' }}
      </button>
    </div>

    <dl class="mt-3 grid grid-cols-2 gap-2 text-xs">
      <div>
        <dt class="text-slate-500">Расстояние</dt>
        <dd class="text-slate-200">{{ formatNumber(photo.distance_cm, ' см') }}</dd>
      </div>
      <div>
        <dt class="text-slate-500">Базовая линия</dt>
        <dd class="text-slate-200">{{ formatNumber(photo.baseline_cm, ' см') }}</dd>
      </div>
      <div v-if="photo.image_size_bytes">
        <dt class="text-slate-500">Размер</dt>
        <dd class="text-slate-200">{{ fileSizeLabel }}</dd>
      </div>
      <div v-if="photo.image_filename">
        <dt class="text-slate-500">Файл</dt>
        <dd class="truncate text-slate-200">{{ photo.image_filename }}</dd>
      </div>
    </dl>
  </div>
</template>

<script setup lang="ts">
import { Camera, Eye, Loader2 } from 'lucide-vue-next'
import type { MotionPhotoRead } from '~/types/api'
import { formatDate, formatNumber } from '~/utils/format'

const props = defineProps<{
  photo: MotionPhotoRead
  loading?: boolean
}>()

defineEmits<{ view: [] }>()

const TRIGGER_LABELS: Record<string, string> = {
  motion: 'Движение',
  alarm: 'Тревога',
  manual: 'Вручную'
}

const triggerLabel = computed(() => TRIGGER_LABELS[props.photo.trigger] ?? props.photo.trigger)

const fileSizeLabel = computed(() => {
  const bytes = props.photo.image_size_bytes
  if (!bytes) return '—'
  if (bytes < 1024) return `${bytes} B`
  if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KB`
  return `${(bytes / (1024 * 1024)).toFixed(1)} MB`
})
</script>
