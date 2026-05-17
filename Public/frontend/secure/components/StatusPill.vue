<template>
  <span
    class="inline-flex items-center gap-1.5 rounded-full border px-2.5 py-1 text-xs font-semibold"
    :class="classes"
  >
    <span class="h-1.5 w-1.5 rounded-full" :class="dotClasses" />
    <slot>{{ label }}</slot>
  </span>
</template>

<script setup lang="ts">
const props = withDefaults(
  defineProps<{
    label?: string
    tone?: 'green' | 'purple' | 'yellow' | 'red' | 'slate'
  }>(),
  {
    label: '',
    tone: 'slate'
  }
)

const classes = computed(() => {
  return {
    green: 'border-brand/30 bg-brand/10 text-brand',
    purple: 'border-accent/40 bg-accent/20 text-purple-100',
    yellow: 'border-amber-300/30 bg-amber-300/10 text-amber-100',
    red: 'border-red-400/30 bg-red-500/10 text-red-100',
    slate: 'border-white/10 bg-white/5 text-slate-300'
  }[props.tone]
})

const dotClasses = computed(() => {
  return {
    green: 'bg-brand',
    purple: 'bg-accent',
    yellow: 'bg-amber-300',
    red: 'bg-red-400',
    slate: 'bg-slate-400'
  }[props.tone]
})
</script>
