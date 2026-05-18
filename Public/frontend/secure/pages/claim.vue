<template>
  <div class="mx-auto max-w-5xl space-y-6">
    <div class="flex flex-col gap-4 lg:flex-row lg:items-end lg:justify-between">
      <div>
        <p class="label">Claim-flow</p>
        <h1 class="mt-1 text-3xl font-semibold text-white">Привязка устройства</h1>
        <p class="mt-2 max-w-2xl text-sm text-slate-400">
          Укажите Wi-Fi сеть, в которой устройство регистрировалось. Dashboard найдет ожидающее устройство и привяжет его к оператору.
        </p>
      </div>
      <NuxtLink class="btn-secondary" to="/">
        <ArrowLeft class="h-4 w-4" />
        К dashboard
      </NuxtLink>
    </div>

    <div class="grid gap-4 md:grid-cols-3">
      <section
        v-for="step in steps"
        :key="step.key"
        class="rounded-lg border p-4"
        :class="step.active ? 'border-brand/40 bg-brand/10' : 'border-white/10 bg-white/[0.03]'"
      >
        <div class="flex items-center gap-3">
          <div class="grid h-9 w-9 place-items-center rounded-md bg-white/5 text-brand">
            <component :is="step.icon" class="h-4 w-4" />
          </div>
          <div>
            <p class="text-sm font-semibold text-white">{{ step.title }}</p>
            <p class="text-xs text-slate-400">{{ step.text }}</p>
          </div>
        </div>
      </section>
    </div>

    <section class="panel p-5">
      <form class="grid gap-4 md:grid-cols-2" @submit.prevent="claim">
        <label class="space-y-2 md:col-span-2">
          <span class="label">SSID</span>
          <input v-model.trim="ssid" class="field" placeholder="FactoryNet" required type="text" />
          <span class="text-xs" :class="ssidValid ? 'text-emerald-300' : 'text-slate-500'">
            {{ ssidValid ? 'SSID заполнен' : 'Введите имя Wi-Fi сети' }}
          </span>
        </label>

        <label class="space-y-2">
          <span class="label">Длина Wi-Fi пароля</span>
          <input v-model.number="passwordLength" class="field" max="128" min="0" required type="number" />
          <span class="text-xs" :class="passwordLengthValid ? 'text-emerald-300' : 'text-slate-500'">
            {{ passwordLengthValid ? 'Длина корректна' : 'От 0 до 128 символов' }}
          </span>
        </label>

        <label class="space-y-2">
          <span class="label">Имя устройства</span>
          <input v-model.trim="deviceName" class="field" placeholder="Workshop air station" type="text" />
          <span class="text-xs text-slate-500">Можно оставить пустым.</span>
        </label>

        <div v-if="error" class="md:col-span-2 rounded-md border border-red-400/30 bg-red-500/10 px-3 py-2 text-sm text-red-100">
          {{ error }}
        </div>

        <div class="md:col-span-2 flex flex-wrap gap-3">
          <button class="btn-primary" type="submit" :disabled="loading || !canSubmit">
            <Loader2 v-if="loading" class="h-4 w-4 animate-spin" />
            <RadioTower v-else class="h-4 w-4" />
            Привязать
          </button>
          <button class="btn-secondary" type="button" :disabled="loading" @click="reset">
            Очистить
          </button>
        </div>
      </form>
    </section>

    <section v-if="claimedDevice" class="panel p-5">
      <div class="flex flex-col gap-4 md:flex-row md:items-center md:justify-between">
        <div>
          <StatusPill tone="green">устройство привязано</StatusPill>
          <h2 class="mt-3 text-xl font-semibold text-white">{{ claimedDevice.name }}</h2>
          <p class="mt-1 text-sm text-slate-400">{{ claimedDevice.device_type }} · {{ shortId(claimedDevice.uuid) }}</p>
        </div>
        <NuxtLink class="btn-primary" :to="`/devices/${claimedDevice.uuid}`">
          Открыть устройство
          <ArrowRight class="h-4 w-4" />
        </NuxtLink>
      </div>
    </section>
  </div>
</template>

<script setup lang="ts">
import { ArrowLeft, ArrowRight, CheckCircle2, Loader2, RadioTower, Wifi } from 'lucide-vue-next'
import type { DeviceClaimResponse, DeviceListItem } from '~/types/api'
import { getApiRequestErrorMessage } from '~/utils/apiClient'
import { shortId } from '~/utils/format'

const api = useApiClient()
const ssid = ref('')
const passwordLength = ref<number | null>(null)
const deviceName = ref('')
const loading = ref(false)
const error = ref('')
const claimedDevice = ref<DeviceListItem | null>(null)

const ssidValid = computed(() => ssid.value.length > 0)
const passwordLengthValid = computed(() => {
  const value = Number(passwordLength.value)
  return Number.isInteger(value) && value >= 0 && value <= 128
})
const canSubmit = computed(() => ssidValid.value && passwordLengthValid.value)
const steps = computed(() => [
  {
    key: 'wifi',
    title: '1. Wi-Fi',
    text: ssidValid.value ? ssid.value : 'SSID и длина пароля',
    icon: Wifi,
    active: !claimedDevice.value
  },
  {
    key: 'claim',
    title: '2. Поиск',
    text: loading.value ? 'Идет привязка' : 'Backend ищет pending device',
    icon: RadioTower,
    active: loading.value
  },
  {
    key: 'done',
    title: '3. Готово',
    text: claimedDevice.value ? claimedDevice.value.name : 'Откройте устройство',
    icon: CheckCircle2,
    active: Boolean(claimedDevice.value)
  }
])

async function claim(): Promise<void> {
  if (!canSubmit.value) {
    return
  }

  loading.value = true
  error.value = ''
  claimedDevice.value = null

  try {
    const payload = await api.request<DeviceClaimResponse>('/devices/claim', {
      method: 'POST',
      body: {
        ssid: ssid.value,
        password_length: Number(passwordLength.value ?? 0),
        device_name: deviceName.value || null
      }
    })
    claimedDevice.value = payload.device
  } catch (caught) {
    error.value = getApiRequestErrorMessage(
      caught,
      'Не удалось привязать устройство. Проверьте, что устройство уже зарегистрировалось.'
    )
  } finally {
    loading.value = false
  }
}

function reset(): void {
  ssid.value = ''
  passwordLength.value = null
  deviceName.value = ''
  error.value = ''
  claimedDevice.value = null
}
</script>
