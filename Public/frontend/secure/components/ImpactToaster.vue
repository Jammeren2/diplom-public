<template>
  <Teleport to="body">
    <div class="pointer-events-none fixed inset-x-0 top-4 z-50 flex flex-col items-center gap-3 px-4 sm:items-end sm:px-6">
      <TransitionGroup name="toast">
        <NuxtLink
          v-for="toast in notifications.toasts.value"
          :key="toast.id"
          class="pointer-events-auto w-full max-w-sm rounded-lg border px-4 py-3 shadow-lg backdrop-blur transition"
          :class="toneClasses(toast.level)"
          :to="toast.deviceUuid ? `/devices/${toast.deviceUuid}` : '/'"
          @click="notifications.dismiss(toast.id)"
        >
          <div class="flex items-start gap-3">
            <component :is="toast.level === 'strong' ? AlertTriangle : Activity" class="mt-0.5 h-5 w-5 shrink-0" />
            <div class="min-w-0 flex-1">
              <div class="flex items-center justify-between gap-2">
                <p class="text-sm font-semibold">
                  {{ toast.level === 'strong' ? 'Сильный удар' : 'Лёгкий удар' }}
                </p>
                <button
                  class="pointer-events-auto -mr-1 rounded p-0.5 opacity-70 transition hover:opacity-100"
                  type="button"
                  @click.stop.prevent="notifications.dismiss(toast.id)"
                >
                  <X class="h-4 w-4" />
                </button>
              </div>
              <p class="truncate text-sm text-white">{{ toast.deviceName }}</p>
              <p class="mt-0.5 text-xs opacity-80">
                {{ formatNumber(toast.acceleration, ' g') }} · {{ formatTime(toast.at) }}
              </p>
            </div>
          </div>
        </NuxtLink>
      </TransitionGroup>
    </div>
  </Teleport>
</template>

<script setup lang="ts">
import { Activity, AlertTriangle, X } from 'lucide-vue-next'
import { formatNumber } from '~/utils/format'

const notifications = useUserNotifications()

function toneClasses(level: 'strong' | 'light'): string {
  return level === 'strong'
    ? 'border-red-400/40 bg-red-500/20 text-red-100'
    : 'border-amber-300/40 bg-amber-400/15 text-amber-100'
}

function formatTime(value: string): string {
  const date = new Date(value)
  if (Number.isNaN(date.getTime())) {
    return value
  }
  return new Intl.DateTimeFormat('ru-RU', { hour: '2-digit', minute: '2-digit', second: '2-digit' }).format(date)
}

onMounted(() => {
  notifications.connect()
})

onBeforeUnmount(() => {
  notifications.disconnect()
})
</script>

<style scoped>
.toast-enter-active,
.toast-leave-active {
  transition: all 0.25s ease;
}
.toast-enter-from {
  opacity: 0;
  transform: translateY(-12px);
}
.toast-leave-to {
  opacity: 0;
  transform: translateX(20px);
}
</style>
