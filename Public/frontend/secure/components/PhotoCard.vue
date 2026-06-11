<template>
  <div class="overflow-hidden rounded-lg border border-white/10 bg-white/[0.03] transition hover:bg-white/[0.06]">
    <!-- Inline image preview -->
    <button
      class="group relative block aspect-video w-full overflow-hidden bg-black/40"
      type="button"
      :disabled="!imageUrl"
      @click="openFullSize"
    >
      <img
        v-if="imageUrl"
        :src="imageUrl"
        :alt="`Фото ${photo.id}`"
        class="h-full w-full object-contain transition group-hover:opacity-90"
      />
      <div v-else-if="imageLoading" class="flex h-full w-full items-center justify-center text-slate-400">
        <Loader2 class="h-6 w-6 animate-spin" />
      </div>
      <div v-else class="flex h-full w-full items-center justify-center px-4 text-center text-xs text-slate-500">
        {{ imageError || 'Изображение недоступно' }}
      </div>
      <span
        v-if="imageUrl"
        class="absolute inset-0 flex items-center justify-center bg-black/0 text-transparent transition group-hover:bg-black/40 group-hover:text-white"
      >
        <Eye class="h-5 w-5" />
      </span>
    </button>

    <div class="p-4">
      <div class="flex items-start justify-between gap-2">
        <div class="space-y-1">
          <div class="flex items-center gap-2">
            <Camera class="h-4 w-4 text-slate-400 shrink-0" />
            <span class="text-sm font-semibold text-white capitalize">{{ triggerLabel }}</span>
            <span v-if="photo.stored_on_sd" class="rounded border border-white/10 bg-white/[0.04] px-1.5 py-0.5 text-xs text-slate-400">SD</span>
          </div>
          <p class="text-xs text-slate-400">{{ formatDate(photo.timestamp) }}</p>
        </div>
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
  </div>
</template>

<script setup lang="ts">
import { Camera, Eye, Loader2 } from 'lucide-vue-next'
import type { MotionPhotoRead } from '~/types/api'
import { getApiRequestErrorMessage } from '~/utils/apiClient'
import { formatDate, formatNumber } from '~/utils/format'

const props = defineProps<{
  photo: MotionPhotoRead
}>()

const api = useApiClient()

const imageUrl = ref<string | null>(null)
const imageLoading = ref(false)
const imageError = ref('')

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

function revokeImage(): void {
  if (imageUrl.value) {
    URL.revokeObjectURL(imageUrl.value)
    imageUrl.value = null
  }
}

async function loadImage(): Promise<void> {
  revokeImage()
  imageLoading.value = true
  imageError.value = ''
  try {
    imageUrl.value = await api.fetchBlobUrl(`/devices/${props.photo.device_uuid}/photos/${props.photo.id}/file`)
  } catch (caught) {
    imageError.value = getApiRequestErrorMessage(caught, 'Не удалось загрузить фото.')
  } finally {
    imageLoading.value = false
  }
}

function openFullSize(): void {
  if (!imageUrl.value) return
  const win = window.open('', '_blank')
  if (win) {
    win.document.write(
      `<img src="${imageUrl.value}" style="max-width:100%;background:#000" alt="photo ${props.photo.id}" />`
    )
  }
}

watch(
  () => `${props.photo.device_uuid}/${props.photo.id}`,
  () => {
    void loadImage()
  }
)

onMounted(() => {
  void loadImage()
})

onBeforeUnmount(() => {
  revokeImage()
})
</script>
