<template>
  <div class="flex items-center gap-1.5">
    <button
      v-for="item in theme.themes"
      :key="item.key"
      class="grid h-7 w-7 place-items-center rounded-full border-2 transition"
      :class="theme.current.value === item.key ? 'scale-110 border-brand' : 'border-white/20 hover:border-white/40'"
      type="button"
      :title="item.label"
      :aria-label="`Тема: ${item.label}`"
      @click="theme.set(item.key)"
    >
      <span
        class="h-4 w-4 rounded-full"
        :style="{ background: `linear-gradient(135deg, ${item.surface} 50%, ${item.brand} 50%)` }"
      />
    </button>
  </div>
</template>

<script setup lang="ts">
const theme = useTheme()
</script>
