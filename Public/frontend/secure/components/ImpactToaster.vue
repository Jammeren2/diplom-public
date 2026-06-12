<template>
  <Teleport to="body">
    <div class="pointer-events-none fixed inset-x-0 top-4 z-50 flex flex-col items-center gap-3 px-4 sm:items-end sm:px-6">
      <TransitionGroup name="toast">
        <NuxtLink
          v-for="toast in notifications.toasts.value"
          :key="toast.id"
          class="pointer-events-auto w-full max-w-sm rounded-lg border px-4 py-3 shadow-lg backdrop-blur transition"
          :class="toneClasses(toast)"
          :to="toastLink(toast)"
          @click="notifications.dismiss(toast.id)"
        >
          <div class="flex items-start gap-3">
            <component :is="toastIcon(toast)" class="mt-0.5 h-5 w-5 shrink-0" />
            <div class="min-w-0 flex-1">
              <div class="flex items-center justify-between gap-2">
                <p class="text-sm font-semibold">{{ toast.description }}</p>
                <button
                  class="pointer-events-auto -mr-1 rounded p-0.5 opacity-70 transition hover:opacity-100"
                  type="button"
                  @click.stop.prevent="notifications.dismiss(toast.id)"
                >
                  <X class="h-4 w-4" />
                </button>
              </div>
              <p class="truncate text-sm text-white">{{ toast.deviceName }}</p>
              <p v-if="toast.location" class="mt-0.5 flex items-center gap-1 text-xs text-white/90">
                <MapPin class="h-3 w-3 shrink-0" />
                <span class="truncate">{{ locationLabel(toast.location) }}</span>
              </p>
              <p v-else class="mt-0.5 text-xs opacity-70">Устройство не привязано к помещению</p>
              <p class="mt-0.5 text-xs opacity-80">{{ formatTime(toast.at) }}</p>
            </div>
          </div>
        </NuxtLink>
      </TransitionGroup>
    </div>
  </Teleport>
</template>

<script setup lang="ts">
import { Activity, AlertTriangle, Camera, Droplets, MapPin, Wind, X } from 'lucide-vue-next'
import type { AlertLocation } from '~/types/api'
import type { AlertToast } from '~/composables/useUserNotifications'

const notifications = useUserNotifications()

function toastIcon(toast: AlertToast) {
  if (toast.kind === 'leak') {
    return Droplets
  }
  if (toast.kind === 'motion') {
    return Camera
  }
  if (toast.kind === 'air') {
    return toast.severity === 'strong' ? AlertTriangle : Wind
  }
  return toast.severity === 'strong' ? AlertTriangle : Activity
}

function toneClasses(toast: AlertToast): string {
  if (toast.kind === 'leak') {
    return 'border-sky-400/40 bg-sky-500/20 text-sky-100'
  }
  if (toast.kind === 'motion') {
    return toast.severity === 'alarm'
      ? 'border-red-400/40 bg-red-500/20 text-red-100'
      : 'border-emerald-400/40 bg-emerald-500/15 text-emerald-100'
  }
  return toast.severity === 'strong'
    ? 'border-red-400/40 bg-red-500/20 text-red-100'
    : 'border-amber-300/40 bg-amber-400/15 text-amber-100'
}

function locationLabel(location: AlertLocation): string {
  const base = `${location.object_name} → ${location.room_name}`
  return location.label ? `${base} · ${location.label}` : base
}

function toastLink(toast: AlertToast): string {
  if (toast.location) {
    return `/objects/${toast.location.object_uuid}?alert=${toast.deviceUuid}`
  }
  return toast.deviceUuid ? `/devices/${toast.deviceUuid}` : '/'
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
