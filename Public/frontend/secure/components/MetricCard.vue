<template>
  <section class="panel p-4">
    <div class="flex items-start justify-between gap-3">
      <div>
        <p class="label">{{ title }}</p>
        <p class="mt-2 text-2xl font-semibold text-white">{{ value }}</p>
      </div>
      <div class="rounded-md border border-white/10 bg-white/5 p-2 text-brand">
        <slot name="icon" />
      </div>
    </div>
    <p v-if="hint" class="mt-3 text-sm text-slate-400">{{ hint }}</p>
  </section>
</template>

<script setup lang="ts">
defineProps<{
  title: string
  value: string | number
  hint?: string
}>()
</script>
