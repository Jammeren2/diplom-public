<template>
  <div class="min-h-screen bg-ink">
    <ImpactToaster />
    <aside
      class="fixed inset-y-0 left-0 z-30 hidden w-64 border-r border-white/10 bg-[#11151c] px-4 py-5 lg:block"
    >
      <div class="flex items-center gap-3">
        <div class="grid h-10 w-10 place-items-center rounded-md bg-brand text-ink">
          <ShieldCheck class="h-5 w-5" />
        </div>
        <div>
          <p class="text-sm font-semibold text-white">Secure Dashboard</p>
          <p class="text-xs text-slate-400">операторский контур</p>
        </div>
      </div>

      <nav class="mt-8 space-y-1">
        <NuxtLink
          v-for="item in navItems"
          :key="item.to"
          class="flex items-center gap-3 rounded-md px-3 py-2 text-sm font-medium text-slate-300 transition hover:bg-white/5 hover:text-white"
          :class="{ 'bg-brand/10 text-brand': isActive(item.to) }"
          :to="item.to"
        >
          <component :is="item.icon" class="h-4 w-4" />
          {{ item.label }}
        </NuxtLink>
      </nav>
    </aside>

    <div class="lg:pl-64">
      <header class="sticky top-0 z-20 border-b border-white/10 bg-ink/90 px-4 py-3 backdrop-blur md:px-6">
        <div class="flex flex-col gap-3 xl:flex-row xl:items-center xl:justify-between">
          <div class="flex flex-wrap items-center gap-2 lg:hidden">
            <NuxtLink
              v-for="item in navItems"
              :key="item.to"
              class="rounded-md border border-white/10 px-3 py-1.5 text-xs font-semibold text-slate-300"
              :class="{ 'border-brand/30 bg-brand/10 text-brand': isActive(item.to) }"
              :to="item.to"
            >
              {{ item.label }}
            </NuxtLink>
          </div>

          <BackendStatus />

          <div class="flex flex-wrap items-center gap-3">
            <ThemeSwitcher />
            <div class="text-right">
              <p class="text-sm font-semibold text-white">{{ auth.user.value?.username }}</p>
              <p class="text-xs text-slate-400">access до {{ tokenTime }}</p>
            </div>
            <button class="btn-secondary px-3" type="button" @click="auth.logout">
              <LogOut class="h-4 w-4" />
              Выйти
            </button>
          </div>
        </div>
      </header>

      <main class="px-4 py-6 md:px-6">
        <slot />
      </main>
    </div>
  </div>
</template>

<script setup lang="ts">
import { Building2, Gauge, LogOut, RadioTower, ShieldCheck, UserCog } from 'lucide-vue-next'

const route = useRoute()
const auth = useAuth()

const navItems = [
  { label: 'Dashboard', to: '/', icon: Gauge },
  { label: 'Объекты', to: '/objects', icon: Building2 },
  { label: 'Claim', to: '/claim', icon: RadioTower },
  { label: 'Сессии', to: '/sessions', icon: UserCog }
]

const tokenTime = computed(() => {
  const value = auth.accessExpiresAt.value
  if (!value) {
    return 'нет данных'
  }

  return new Intl.DateTimeFormat('ru-RU', {
    hour: '2-digit',
    minute: '2-digit',
    second: '2-digit'
  }).format(new Date(value))
})

function isActive(path: string): boolean {
  return path === '/' ? route.path === '/' : route.path.startsWith(path)
}

onMounted(() => {
  void auth.loadCurrentUser()
})
</script>
