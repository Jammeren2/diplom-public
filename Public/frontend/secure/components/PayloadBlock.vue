<template>
  <pre
    class="max-h-[520px] overflow-auto rounded-md border border-white/10 bg-black/20 p-4 text-xs leading-5 text-slate-200"
  >{{ formatted }}</pre>
</template>

<script setup lang="ts">
const props = defineProps<{
  value: unknown
}>()

const formatted = computed(() => JSON.stringify(props.value ?? {}, null, 2))
</script>
