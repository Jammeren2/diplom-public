<template>
  <section class="grid w-full gap-6 lg:grid-cols-[1fr_440px]">
    <div class="hidden flex-col justify-between rounded-lg border border-white/10 bg-[#11151c] p-8 lg:flex">
      <div>
        <div class="inline-flex items-center gap-2 rounded-full border border-brand/30 bg-brand/10 px-3 py-1 text-sm text-brand">
          <ShieldCheck class="h-4 w-4" />
          Diplom Secure
        </div>
        <h1 class="mt-8 max-w-xl text-4xl font-semibold leading-tight text-white">
          Панель оператора для мониторинга устройств и событий безопасности
        </h1>
      </div>

      <div class="grid gap-3 text-sm text-slate-300">
        <div class="flex items-center gap-3">
          <Activity class="h-5 w-5 text-brand" />
          Телеметрия, статусы и история событий
        </div>
        <div class="flex items-center gap-3">
          <RadioTower class="h-5 w-5 text-brand" />
          Привязка устройств через claim-flow
        </div>
        <div class="flex items-center gap-3">
          <Settings class="h-5 w-5 text-brand" />
          Управление конфигурацией устройств
        </div>
      </div>
    </div>

    <form class="panel p-6" novalidate @submit.prevent="submit">
      <div class="flex items-center justify-between gap-4">
        <div>
          <p class="label">Доступ</p>
          <h2 class="mt-1 text-2xl font-semibold text-white">
            {{ mode === 'login' ? 'Вход в систему' : 'Регистрация оператора' }}
          </h2>
        </div>
        <div class="grid h-11 w-11 place-items-center rounded-md bg-accent/25 text-purple-100">
          <LogIn v-if="mode === 'login'" class="h-5 w-5" />
          <UserPlus v-else class="h-5 w-5" />
        </div>
      </div>

      <div class="mt-6 grid grid-cols-2 rounded-md border border-white/10 bg-ink/70 p-1">
        <button
          class="rounded px-3 py-2 text-sm font-semibold transition"
          :class="mode === 'login' ? 'bg-brand text-ink' : 'text-slate-300 hover:bg-white/5'"
          type="button"
          @click="mode = 'login'"
        >
          Вход
        </button>
        <button
          class="rounded px-3 py-2 text-sm font-semibold transition"
          :class="mode === 'register' ? 'bg-brand text-ink' : 'text-slate-300 hover:bg-white/5'"
          type="button"
          @click="mode = 'register'"
        >
          Регистрация
        </button>
      </div>

      <div class="mt-6 space-y-4">
        <label class="space-y-2">
          <span class="label">Имя пользователя</span>
          <input
            v-model.trim="username"
            autocomplete="username"
            class="field"
            minlength="3"
            placeholder="operator"
            required
            type="text"
          />
        </label>

        <label class="space-y-2">
          <span class="label">Пароль</span>
          <input
            v-model="password"
            :autocomplete="mode === 'login' ? 'current-password' : 'new-password'"
            class="field"
            minlength="8"
            placeholder="минимум 8 символов"
            required
            type="password"
          />
        </label>
      </div>

      <div v-if="error" class="mt-5 rounded-md border border-red-400/30 bg-red-500/10 px-3 py-2 text-sm text-red-100">
        {{ error }}
        <div v-if="errorDetails" class="mt-2 break-all text-xs text-red-100/80">
          {{ errorDetails }}
        </div>
      </div>

      <button class="btn-primary mt-6 w-full" type="submit" :disabled="auth.pending.value">
        <Loader2 v-if="auth.pending.value" class="h-4 w-4 animate-spin" />
        <LogIn v-else-if="mode === 'login'" class="h-4 w-4" />
        <UserPlus v-else class="h-4 w-4" />
        {{ mode === 'login' ? 'Войти' : 'Создать аккаунт' }}
      </button>
    </form>
  </section>
</template>

<script setup lang="ts">
import { Activity, Loader2, LogIn, RadioTower, Settings, ShieldCheck, UserPlus } from 'lucide-vue-next'
import { getApiRequestErrorMessage, isApiRequestError } from '~/utils/apiClient'

definePageMeta({
  layout: 'auth',
  public: true
})

const auth = useAuth()
const mode = ref<'login' | 'register'>('login')
const username = ref('')
const password = ref('')
const error = ref('')
const errorDetails = ref('')

async function submit(): Promise<void> {
  error.value = ''
  errorDetails.value = ''

  try {
    if (mode.value === 'login') {
      await auth.login(username.value, password.value)
    } else {
      await auth.register(username.value, password.value)
    }

    await navigateTo('/')
  } catch (caught) {
    error.value = getApiRequestErrorMessage(
      caught,
      'Не удалось выполнить запрос. Проверьте backend и параметры доступа.'
    )
    if (isApiRequestError(caught) && caught.payload && typeof caught.payload === 'object') {
      const payload = caught.payload as { url?: unknown; message?: unknown }
      errorDetails.value = [payload.url, payload.message].filter(Boolean).join(' | ')
    }
  }
}
</script>
