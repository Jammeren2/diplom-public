<template>
  <div class="mx-auto max-w-4xl space-y-6">
    <div>
      <p class="label">Claim-flow</p>
      <h1 class="mt-1 text-3xl font-semibold text-white">Привязка устройства</h1>
      <p class="mt-2 text-sm text-slate-400">
        Dashboard отправляет SSID и длину Wi-Fi пароля на `/api/v1/devices/claim`; backend сам находит ожидающие устройства.
      </p>
    </div>

    <section class="panel p-5">
      <form class="grid gap-4 md:grid-cols-2" @submit.prevent="claim">
        <label class="space-y-2 md:col-span-2">
          <span class="label">SSID</span>
          <input v-model.trim="ssid" class="field" placeholder="FactoryNet" required type="text" />
        </label>

        <label class="space-y-2">
          <span class="label">Длина Wi-Fi пароля</span>
          <input v-model.number="passwordLength" class="field" max="128" min="0" required type="number" />
        </label>

        <label class="space-y-2">
          <span class="label">Имя устройства</span>
          <input v-model.trim="deviceName" class="field" placeholder="Workshop air station" type="text" />
        </label>

        <div v-if="error" class="md:col-span-2 rounded-md border border-red-400/30 bg-red-500/10 px-3 py-2 text-sm text-red-100">
          {{ error }}
        </div>

        <div class="md:col-span-2 flex flex-wrap gap-3">
          <button class="btn-primary" type="submit" :disabled="loading">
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

      <PayloadBlock class="mt-4" :value="claimedDevice" />
    </section>
  </div>
</template>

<script setup lang="ts">
import { ArrowRight, Loader2, RadioTower } from 'lucide-vue-next'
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

async function claim(): Promise<void> {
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
