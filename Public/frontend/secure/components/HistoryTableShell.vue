<template>
  <section class="panel overflow-hidden">
    <div class="flex flex-col gap-3 border-b border-white/10 p-4 md:flex-row md:items-center md:justify-between">
      <div>
        <p class="label">{{ title }}</p>
        <h2 class="mt-1 text-lg font-semibold text-white">
          {{ total }} записей
        </h2>
      </div>
      <div class="flex flex-wrap items-center gap-2">
        <button class="btn-secondary px-3 py-1.5 text-xs" type="button" :disabled="offset <= 0" @click="$emit('prev')">
          Назад
        </button>
        <span class="rounded-md border border-white/10 bg-white/[0.04] px-3 py-1.5 text-xs text-slate-300">
          {{ offset + 1 }}-{{ visibleTo }}
        </span>
        <button class="btn-secondary px-3 py-1.5 text-xs" type="button" :disabled="!hasMore" @click="$emit('next')">
          Вперед
        </button>
      </div>
    </div>

    <div v-if="total <= 0" class="p-6 text-sm text-slate-400">
      <slot name="empty">Нет данных.</slot>
    </div>
    <div v-else class="max-h-[560px] overflow-auto">
      <slot />
    </div>
  </section>
</template>

<script setup lang="ts">
const props = defineProps<{
  title: string
  total: number
  limit: number
  offset: number
  hasMore: boolean
}>()

defineEmits<{
  prev: []
  next: []
}>()

const visibleTo = computed(() => Math.min(props.total, props.offset + props.limit))
</script>
