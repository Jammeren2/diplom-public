<template>
  <div class="space-y-6">
    <div class="flex flex-col gap-4 xl:flex-row xl:items-end xl:justify-between">
      <div>
        <NuxtLink class="inline-flex items-center gap-2 text-sm text-slate-400 hover:text-white" to="/objects">
          <ArrowLeft class="h-4 w-4" />
          К объектам
        </NuxtLink>
        <template v-if="!editing">
          <div class="mt-3 flex flex-wrap items-center gap-3">
            <h1 class="text-3xl font-semibold text-white">{{ detail?.name ?? 'Объект' }}</h1>
            <StatusPill v-if="detail" :tone="detail.is_owner ? 'green' : 'purple'">
              {{ detail.is_owner ? 'владелец' : `доступ от ${detail.owner_username ?? '—'}` }}
            </StatusPill>
            <button
              v-if="detail?.is_owner"
              class="rounded p-1 text-slate-400 hover:text-white"
              type="button"
              title="Редактировать объект"
              @click="startEdit"
            >
              <Pencil class="h-4 w-4" />
            </button>
          </div>
          <p v-if="detail?.description" class="mt-1 max-w-2xl text-sm text-slate-400">{{ detail.description }}</p>
        </template>
        <form v-else class="mt-3 max-w-xl space-y-2" @submit.prevent="saveEdit">
          <input v-model.trim="editName" class="field" placeholder="Название объекта" required type="text" />
          <textarea v-model.trim="editDescription" class="field" rows="2" placeholder="Описание (необязательно)"></textarea>
          <div class="flex gap-2">
            <button class="btn-primary px-3 py-1.5 text-sm" type="submit" :disabled="savingEdit || !editName">
              <Check class="h-4 w-4" />
              Сохранить
            </button>
            <button class="btn-secondary px-3 py-1.5 text-sm" type="button" @click="editing = false">
              Отмена
            </button>
          </div>
        </form>
      </div>
      <div class="flex flex-wrap gap-3">
        <button v-if="detail?.is_owner" class="btn-danger" type="button" :disabled="busy" @click="deleteObject">
          <Trash2 class="h-4 w-4" />
          Удалить объект
        </button>
        <button class="btn-primary" type="button" :disabled="loading" @click="reloadAll">
          <RefreshCw class="h-4 w-4" :class="{ 'animate-spin': loading }" />
          Обновить
        </button>
      </div>
    </div>

    <div v-if="error" class="rounded-md border border-red-400/30 bg-red-500/10 px-4 py-3 text-sm text-red-100">
      {{ error }}
    </div>

    <section v-if="loading && !detail" class="panel p-6 text-sm text-slate-400">Загрузка объекта...</section>

    <template v-else-if="detail">
      <div class="grid gap-6 xl:grid-cols-[280px_1fr]">
        <!-- Rooms sidebar -->
        <section class="panel p-4">
          <div class="mb-3 flex items-center justify-between">
            <p class="label">Помещения</p>
            <span class="text-xs text-slate-500">{{ detail.rooms.length }}</span>
          </div>
          <div v-if="!detail.rooms.length" class="rounded-md border border-white/10 bg-white/[0.02] p-3 text-sm text-slate-400">
            Помещений пока нет.
          </div>
          <div class="space-y-1">
            <button
              v-for="room in detail.rooms"
              :key="room.uuid"
              class="flex w-full items-center justify-between gap-2 rounded-md px-3 py-2 text-left text-sm font-medium transition"
              :class="room.uuid === selectedRoomUuid ? 'bg-brand/15 text-brand' : 'text-slate-300 hover:bg-white/5'"
              type="button"
              @click="selectRoom(room.uuid)"
            >
              <span class="inline-flex items-center gap-2 truncate">
                <DoorOpen class="h-4 w-4 shrink-0" />
                {{ room.name }}
              </span>
              <span class="rounded-full bg-white/10 px-1.5 text-xs text-slate-300">{{ room.placements.length }}</span>
            </button>
          </div>

          <form v-if="detail.is_owner" class="mt-4 flex gap-2" @submit.prevent="createRoom">
            <input v-model.trim="newRoomName" class="field" placeholder="Новое помещение" type="text" />
            <button class="btn-primary px-3" type="submit" :disabled="creatingRoom || !newRoomName">
              <Plus class="h-4 w-4" />
            </button>
          </form>
        </section>

        <!-- Plan editor -->
        <section class="panel p-4">
          <div v-if="!selectedRoom" class="p-6 text-sm text-slate-400">
            Выберите помещение слева{{ detail.is_owner ? ' или создайте новое' : '' }}.
          </div>

          <template v-else>
            <div class="mb-4 flex flex-col gap-3 lg:flex-row lg:items-center lg:justify-between">
              <div class="flex items-center gap-2">
                <h2 class="text-xl font-semibold text-white">{{ selectedRoom.name }}</h2>
                <template v-if="detail.is_owner">
                  <button class="rounded p-1 text-slate-400 hover:text-white" type="button" title="Переименовать" @click="renameRoom">
                    <Pencil class="h-4 w-4" />
                  </button>
                  <button class="rounded p-1 text-slate-400 hover:text-red-300" type="button" title="Удалить помещение" @click="deleteRoom">
                    <Trash2 class="h-4 w-4" />
                  </button>
                </template>
              </div>

              <div v-if="detail.is_owner" class="flex flex-wrap items-center gap-2">
                <label class="btn-secondary cursor-pointer px-3 py-1.5 text-xs">
                  <Upload class="h-3.5 w-3.5" />
                  {{ selectedRoom.has_plan ? 'Сменить план' : 'Загрузить план' }}
                  <input class="hidden" type="file" accept="image/png,image/jpeg,image/webp,image/svg+xml" @change="onPlanFile" />
                </label>
              </div>
            </div>

            <!-- Placement toolbar -->
            <div v-if="detail.is_owner" class="mb-3 flex flex-wrap items-end gap-2">
              <label class="space-y-1">
                <span class="label">Добавить устройство</span>
                <select v-model="deviceToPlace" class="field py-1.5 text-sm">
                  <option value="">— выберите устройство —</option>
                  <option v-for="device in placeableDevices" :key="device.uuid" :value="device.uuid">
                    {{ device.name }} ({{ device.device_type }}){{ placedHint(device) }}
                  </option>
                </select>
              </label>
              <button
                class="btn-primary px-3 py-1.5 text-xs"
                type="button"
                :class="{ 'ring-2 ring-brand': placing }"
                :disabled="!deviceToPlace"
                @click="placing = !placing"
              >
                <Crosshair class="h-3.5 w-3.5" />
                {{ placing ? 'Кликните на плане…' : 'Поставить на план' }}
              </button>
            </div>

            <!-- Plan canvas: zoomable / pannable viewport (mouse + touch) -->
            <div
              ref="planEl"
<<<<<<< HEAD
<<<<<<< Updated upstream
              class="relative overflow-hidden rounded-lg border border-white/10 bg-[#0d1117] select-none"
              :class="{ 'cursor-crosshair': placing }"
              @click="onPlanClick"
            >
              <img
                v-if="planUrl"
                :src="planUrl"
                class="block w-full select-none"
                draggable="false"
                alt="План помещения"
              />
              <div v-else class="plan-grid" style="aspect-ratio: 16 / 9"></div>
=======
              class="relative w-full touch-none select-none overflow-hidden rounded-lg border border-white/10 bg-[#0d1117]"
              :class="placing ? 'cursor-crosshair' : 'cursor-grab'"
              :style="{ aspectRatio: planAspect }"
              @pointerdown="onStagePointerDown"
              @wheel.prevent="onStageWheel"
            >
=======
              class="relative aspect-[16/9] w-full touch-none select-none overflow-hidden rounded-lg border border-white/10 bg-[#0d1117]"
              :class="placing ? 'cursor-crosshair' : 'cursor-grab'"
              @pointerdown="onStagePointerDown"
              @wheel.prevent="onStageWheel"
            >
>>>>>>> 985b727c76671b46a8e67e8ec8ca1e1b098a56a4
              <div class="absolute left-0 top-0 w-full origin-top-left will-change-transform" :style="contentStyle">
                <img
                  v-if="planUrl"
                  ref="surfaceEl"
                  :src="planUrl"
                  class="pointer-events-none block w-full select-none"
                  draggable="false"
                  alt="План помещения"
<<<<<<< HEAD
                  @load="onPlanImageLoad"
                />
                <div v-else ref="surfaceEl" class="plan-grid w-full" style="aspect-ratio: 16 / 9"></div>
>>>>>>> Stashed changes
=======
                />
                <div v-else ref="surfaceEl" class="plan-grid w-full" style="aspect-ratio: 16 / 9"></div>
>>>>>>> 985b727c76671b46a8e67e8ec8ca1e1b098a56a4

                <button
                  v-for="pin in selectedRoom.placements"
                  :key="pin.uuid"
                  class="absolute z-10 -translate-x-1/2 -translate-y-1/2"
                  :style="pinStyle(pin)"
                  type="button"
                  :title="pinTitle(pin)"
                  @pointerdown="onPinPointerDown(pin, $event)"
                  @click.stop
                >
                  <span
                    class="grid h-7 w-7 place-items-center rounded-full border-2 text-white shadow-lg transition"
                    :class="pinClasses(pin)"
                  >
                    <component :is="pinIcon(pin)" class="h-3.5 w-3.5" />
                  </span>
                  <span class="pointer-events-none absolute left-1/2 top-full mt-0.5 -translate-x-1/2 whitespace-nowrap rounded bg-black/70 px-1.5 py-0.5 text-[10px] text-white">
                    {{ pin.device_name }}<template v-if="pin.label"> · {{ pin.label }}</template>
                  </span>
                </button>
              </div>

              <!-- Zoom controls -->
              <div class="absolute bottom-2 right-2 flex flex-col gap-1">
                <button class="grid h-8 w-8 place-items-center rounded-md border border-white/10 bg-ink/80 text-white transition hover:bg-ink" type="button" title="Приблизить" @click="zoomByButton(1.25)"><ZoomIn class="h-4 w-4" /></button>
                <button class="grid h-8 w-8 place-items-center rounded-md border border-white/10 bg-ink/80 text-white transition hover:bg-ink" type="button" title="Отдалить" @click="zoomByButton(0.8)"><ZoomOut class="h-4 w-4" /></button>
                <button class="grid h-8 w-8 place-items-center rounded-md border border-white/10 bg-ink/80 text-white transition hover:bg-ink" type="button" title="Сбросить вид" @click="resetView"><Maximize class="h-4 w-4" /></button>
              </div>
            </div>

            <p class="mt-2 text-xs text-slate-500">
              Колесо/пинч — масштаб, перетаскивание — перемещение по плану.
              <template v-if="detail.is_owner">Маркер перетаскивается для смены позиции. </template>
            </p>

            <!-- Placement list -->
            <div v-if="selectedRoom.placements.length" class="mt-4 space-y-2">
              <div
                v-for="pin in selectedRoom.placements"
                :key="pin.uuid"
                class="flex items-center justify-between gap-3 rounded-md border border-white/10 bg-white/[0.02] px-3 py-2 text-sm"
                :class="{ 'border-red-400/40 bg-red-500/10': pin.device_uuid === highlightedDeviceUuid }"
              >
                <div class="min-w-0">
                  <NuxtLink class="font-semibold text-white hover:text-brand" :to="`/devices/${pin.device_uuid}`">
                    {{ pin.device_name }}
                  </NuxtLink>
                  <span class="ml-2 text-xs text-slate-500">{{ pin.device_type }}</span>
                </div>
                <div class="flex items-center gap-2">
                  <input
                    v-if="detail.is_owner"
                    :value="pin.label ?? ''"
                    class="field w-40 py-1 text-xs"
                    placeholder="метка (у окна…)"
                    type="text"
                    @change="updateLabel(pin, ($event.target as HTMLInputElement).value)"
                  />
                  <button v-if="detail.is_owner" class="rounded p-1 text-slate-400 hover:text-red-300" type="button" title="Убрать с плана" @click="removePin(pin)">
                    <X class="h-4 w-4" />
                  </button>
                </div>
              </div>
            </div>
          </template>
        </section>
      </div>
    </template>

    <PlanEditorModal
      v-if="editorFile"
      :file="editorFile"
      @confirm="onEditorConfirm"
      @close="editorFile = null"
    />
  </div>
</template>

<script setup lang="ts">
import {
  Activity,
  AlertTriangle,
  ArrowLeft,
  Check,
  Cpu,
  Crosshair,
  DoorOpen,
  Droplets,
  Maximize,
  Pencil,
  Plus,
  RefreshCw,
  Trash2,
  Upload,
  X,
  ZoomIn,
  ZoomOut
} from 'lucide-vue-next'
import type { ObjectDetail, ObjectListItem, PlaceableDevice, PlacementRead } from '~/types/api'
import { getApiRequestErrorMessage } from '~/utils/apiClient'

const route = useRoute()
const api = useApiClient()
const notifications = useUserNotifications()
const objectUuid = computed(() => String(route.params.uuid))

const detail = ref<ObjectDetail | null>(null)
const placeableDevices = ref<PlaceableDevice[]>([])
const loading = ref(false)
const busy = ref(false)
const error = ref('')
const selectedRoomUuid = ref<string | null>(null)
const newRoomName = ref('')
const creatingRoom = ref(false)
const deviceToPlace = ref('')
const placing = ref(false)
const highlightedDeviceUuid = ref<string | null>(null)
const editing = ref(false)
const editName = ref('')
const editDescription = ref('')
const savingEdit = ref(false)

const planEl = ref<HTMLElement | null>(null)
const surfaceEl = ref<HTMLElement | null>(null)
const planUrl = ref<string | null>(null)
const editorFile = ref<File | null>(null)
let planObjectUrl: string | null = null
let highlightTimer: ReturnType<typeof setTimeout> | null = null

<<<<<<< HEAD
<<<<<<< Updated upstream
=======
// ── Plan viewport (zoom + pan) ────────────────────────────────────────────────
const DEFAULT_PLAN_ASPECT = '16 / 9'
const planAspect = ref(DEFAULT_PLAN_ASPECT)
=======
// ── Plan viewport (zoom + pan) ────────────────────────────────────────────────
>>>>>>> 985b727c76671b46a8e67e8ec8ca1e1b098a56a4
const viewScale = ref(1)
const viewTx = ref(0)
const viewTy = ref(0)
const contentStyle = computed(() => ({
  transform: `translate(${viewTx.value}px, ${viewTy.value}px) scale(${viewScale.value})`
}))
const viewPointers = new Map<number, { x: number; y: number }>()
let panLast: { x: number; y: number } | null = null
let pinchDist = 0
let pinchScale0 = 1
let pressStart: { x: number; y: number } | null = null

<<<<<<< HEAD
>>>>>>> Stashed changes
=======
>>>>>>> 985b727c76671b46a8e67e8ec8ca1e1b098a56a4
const selectedRoom = computed(() => detail.value?.rooms.find((room) => room.uuid === selectedRoomUuid.value) ?? null)

async function loadDetail(silent = false): Promise<void> {
  if (!silent) {
    loading.value = true
    error.value = ''
  }
  try {
    const payload = await api.request<ObjectDetail>(`/objects/${objectUuid.value}`)
    detail.value = payload
    if (!selectedRoomUuid.value && payload.rooms.length) {
      await selectRoom(payload.rooms[0].uuid)
    } else if (selectedRoomUuid.value && !payload.rooms.some((room) => room.uuid === selectedRoomUuid.value)) {
      selectedRoomUuid.value = payload.rooms[0]?.uuid ?? null
      await loadPlan()
    }
  } catch (caught) {
    if (!silent) {
      error.value = getApiRequestErrorMessage(caught, 'Не удалось загрузить объект.')
    }
  } finally {
    if (!silent) {
      loading.value = false
    }
  }
}

async function loadDevices(silent = false): Promise<void> {
  try {
    placeableDevices.value = await api.request<PlaceableDevice[]>('/objects/placeable-devices')
  } catch (caught) {
    if (!silent) {
      error.value = getApiRequestErrorMessage(caught, 'Не удалось загрузить список устройств.')
    }
  }
}

async function reloadAll(): Promise<void> {
  await Promise.all([loadDetail(), loadDevices()])
}

async function selectRoom(roomUuid: string): Promise<void> {
  selectedRoomUuid.value = roomUuid
  placing.value = false
  await loadPlan()
}

async function loadPlan(): Promise<void> {
  revokePlan()
  planUrl.value = null
<<<<<<< HEAD
<<<<<<< Updated upstream
=======
  planAspect.value = DEFAULT_PLAN_ASPECT
  resetView()
>>>>>>> Stashed changes
=======
  resetView()
>>>>>>> 985b727c76671b46a8e67e8ec8ca1e1b098a56a4
  const room = selectedRoom.value
  if (!room || !room.has_plan) {
    return
  }
  try {
    const url = await api.fetchBlobUrl(`/objects/${objectUuid.value}/rooms/${room.uuid}/plan/file`)
    planObjectUrl = url
    planUrl.value = url
  } catch {
    planUrl.value = null
  }
}

function revokePlan(): void {
  if (planObjectUrl) {
    URL.revokeObjectURL(planObjectUrl)
    planObjectUrl = null
  }
}

// ── Rooms ──────────────────────────────────────────────────────────────────
async function createRoom(): Promise<void> {
  if (!newRoomName.value) {
    return
  }
  creatingRoom.value = true
  error.value = ''
  try {
    await api.request(`/objects/${objectUuid.value}/rooms`, { method: 'POST', body: { name: newRoomName.value } })
    newRoomName.value = ''
    await loadDetail(true)
    const created = detail.value?.rooms[detail.value.rooms.length - 1]
    if (created) {
      await selectRoom(created.uuid)
    }
  } catch (caught) {
    error.value = getApiRequestErrorMessage(caught, 'Не удалось создать помещение.')
  } finally {
    creatingRoom.value = false
  }
}

async function renameRoom(): Promise<void> {
  const room = selectedRoom.value
  if (!room) {
    return
  }
  const name = window.prompt('Новое название помещения', room.name)?.trim()
  if (!name || name === room.name) {
    return
  }
  try {
    await api.request(`/objects/${objectUuid.value}/rooms/${room.uuid}`, { method: 'PATCH', body: { name } })
    await loadDetail(true)
  } catch (caught) {
    error.value = getApiRequestErrorMessage(caught, 'Не удалось переименовать помещение.')
  }
}

async function deleteRoom(): Promise<void> {
  const room = selectedRoom.value
  if (!room || !window.confirm(`Удалить помещение «${room.name}» и все его привязки?`)) {
    return
  }
  try {
    await api.request(`/objects/${objectUuid.value}/rooms/${room.uuid}`, { method: 'DELETE' })
    selectedRoomUuid.value = null
    await Promise.all([loadDetail(true), loadDevices(true)])
  } catch (caught) {
    error.value = getApiRequestErrorMessage(caught, 'Не удалось удалить помещение.')
  }
}

function onPlanFile(event: Event): void {
  const input = event.target as HTMLInputElement
  const file = input.files?.[0]
  if (file && selectedRoom.value) {
    editorFile.value = file
  }
  input.value = ''
}

async function onEditorConfirm(blob: Blob): Promise<void> {
  editorFile.value = null
  if (!selectedRoom.value) {
    return
  }
  const form = new FormData()
  form.append('image', blob, 'plan.jpg')
  busy.value = true
  error.value = ''
  try {
    await api.requestForm(`/objects/${objectUuid.value}/rooms/${selectedRoom.value.uuid}/plan`, form)
    await loadDetail(true)
    await loadPlan()
  } catch (caught) {
    error.value = getApiRequestErrorMessage(caught, 'Не удалось загрузить план.')
  } finally {
    busy.value = false
  }
}

// ── Placements ───────────────────────────────────────────────────────────────
function clamp(value: number, min: number, max: number): number {
  return Math.min(max, Math.max(min, value))
}

// Fraction (0..1) relative to the plan surface — its rect already reflects the
// current zoom/pan transform, so this is correct at any scale and on touch.
function fractionFromEvent(event: { clientX: number; clientY: number }): { x: number; y: number } | null {
  const el = surfaceEl.value
  if (!el) {
    return null
  }
  const rect = el.getBoundingClientRect()
  if (rect.width === 0 || rect.height === 0) {
    return null
  }
  return {
    x: clamp((event.clientX - rect.left) / rect.width, 0, 1),
    y: clamp((event.clientY - rect.top) / rect.height, 0, 1)
  }
}

async function placeAt(event: { clientX: number; clientY: number }): Promise<void> {
  if (!placing.value || !deviceToPlace.value || !selectedRoom.value) {
    return
  }
  const fraction = fractionFromEvent(event)
  if (!fraction) {
    return
  }
  await savePlacement(deviceToPlace.value, fraction.x, fraction.y)
  placing.value = false
  deviceToPlace.value = ''
}

<<<<<<< HEAD
<<<<<<< Updated upstream
=======
=======
>>>>>>> 985b727c76671b46a8e67e8ec8ca1e1b098a56a4
// ── Pan / zoom (mouse wheel, drag, pinch) ─────────────────────────────────────
function stagePoint(event: { clientX: number; clientY: number }): { x: number; y: number } {
  const rect = planEl.value?.getBoundingClientRect()
  return rect ? { x: event.clientX - rect.left, y: event.clientY - rect.top } : { x: 0, y: 0 }
}

function dist(a: { x: number; y: number }, b: { x: number; y: number }): number {
  return Math.hypot(a.x - b.x, a.y - b.y)
}

function clampView(): void {
  const stage = planEl.value
  const surface = surfaceEl.value
  if (!stage || !surface) {
    return
  }
  const contentW = surface.offsetWidth * viewScale.value
  const contentH = surface.offsetHeight * viewScale.value
  viewTx.value = clamp(viewTx.value, Math.min(0, stage.clientWidth - contentW), 0)
  viewTy.value = clamp(viewTy.value, Math.min(0, stage.clientHeight - contentH), 0)
}

function zoomTo(nextScale: number, cx: number, cy: number): void {
  const next = clamp(nextScale, 1, 6)
  const ratio = next / viewScale.value
  viewTx.value = cx - (cx - viewTx.value) * ratio
  viewTy.value = cy - (cy - viewTy.value) * ratio
  viewScale.value = next
  clampView()
}

function zoomByButton(factor: number): void {
  const stage = planEl.value
  if (stage) {
    zoomTo(viewScale.value * factor, stage.clientWidth / 2, stage.clientHeight / 2)
  }
}

function resetView(): void {
  viewScale.value = 1
  viewTx.value = 0
  viewTy.value = 0
}

<<<<<<< HEAD
// Match the viewport to the plan's real aspect ratio so it fits without letterboxing.
function onPlanImageLoad(event: Event): void {
  const img = event.target as HTMLImageElement
  if (img.naturalWidth && img.naturalHeight) {
    planAspect.value = `${img.naturalWidth} / ${img.naturalHeight}`
  }
  resetView()
}

=======
>>>>>>> 985b727c76671b46a8e67e8ec8ca1e1b098a56a4
function onStagePointerDown(event: PointerEvent): void {
  viewPointers.set(event.pointerId, { x: event.clientX, y: event.clientY })
  pressStart = { x: event.clientX, y: event.clientY }
  if (viewPointers.size === 2) {
    const [a, b] = [...viewPointers.values()]
    pinchDist = dist(a, b)
    pinchScale0 = viewScale.value
    panLast = null
  } else {
    panLast = { x: event.clientX, y: event.clientY }
  }
  window.addEventListener('pointermove', onStagePointerMove)
  window.addEventListener('pointerup', onStagePointerUp)
  window.addEventListener('pointercancel', onStagePointerUp)
}

function onStagePointerMove(event: PointerEvent): void {
  if (!viewPointers.has(event.pointerId)) {
    return
  }
  viewPointers.set(event.pointerId, { x: event.clientX, y: event.clientY })

  if (viewPointers.size >= 2 && pinchDist > 0) {
    const [a, b] = [...viewPointers.values()]
    const mid = stagePoint({ clientX: (a.x + b.x) / 2, clientY: (a.y + b.y) / 2 })
    zoomTo(pinchScale0 * (dist(a, b) / pinchDist), mid.x, mid.y)
    return
  }

  if (panLast && !placing.value) {
    viewTx.value += event.clientX - panLast.x
    viewTy.value += event.clientY - panLast.y
    panLast = { x: event.clientX, y: event.clientY }
    clampView()
  }
}

async function onStagePointerUp(event: PointerEvent): Promise<void> {
  const start = pressStart
  viewPointers.delete(event.pointerId)
  if (viewPointers.size === 1) {
    const remaining = [...viewPointers.values()][0]
    panLast = { x: remaining.x, y: remaining.y }
    pinchDist = 0
    return
  }
  if (viewPointers.size === 0) {
    panLast = null
    pinchDist = 0
    pressStart = null
    window.removeEventListener('pointermove', onStagePointerMove)
    window.removeEventListener('pointerup', onStagePointerUp)
    window.removeEventListener('pointercancel', onStagePointerUp)
    // A tap (negligible movement) in placing mode drops the pin.
    if (placing.value && start && Math.hypot(event.clientX - start.x, event.clientY - start.y) < 6) {
      await placeAt(event)
    }
  }
}

function onStageWheel(event: WheelEvent): void {
  const point = stagePoint(event)
  zoomTo(viewScale.value * (event.deltaY < 0 ? 1.1 : 0.9), point.x, point.y)
}

<<<<<<< HEAD
>>>>>>> Stashed changes
=======
>>>>>>> 985b727c76671b46a8e67e8ec8ca1e1b098a56a4
async function savePlacement(deviceUuid: string, x: number, y: number, label?: string | null): Promise<void> {
  if (!selectedRoom.value) {
    return
  }
  error.value = ''
  try {
    await api.request(`/objects/${objectUuid.value}/rooms/${selectedRoom.value.uuid}/placements`, {
      method: 'PUT',
      body: { device_uuid: deviceUuid, pos_x: x, pos_y: y, label: label ?? null }
    })
    await Promise.all([loadDetail(true), loadDevices(true)])
  } catch (caught) {
    error.value = getApiRequestErrorMessage(caught, 'Не удалось разместить устройство.')
  }
}

async function updateLabel(pin: PlacementRead, label: string): Promise<void> {
  await savePlacement(pin.device_uuid, pin.pos_x, pin.pos_y, label.trim() || null)
}

async function removePin(pin: PlacementRead): Promise<void> {
  if (!selectedRoom.value) {
    return
  }
  try {
    await api.request(`/objects/${objectUuid.value}/rooms/${selectedRoom.value.uuid}/placements/${pin.device_uuid}`, {
      method: 'DELETE'
    })
    await Promise.all([loadDetail(true), loadDevices(true)])
  } catch (caught) {
    error.value = getApiRequestErrorMessage(caught, 'Не удалось убрать устройство.')
  }
}

// Drag a pin to move it.
let dragPin: PlacementRead | null = null

function onPinPointerDown(pin: PlacementRead, event: PointerEvent): void {
  if (!detail.value?.is_owner) {
    return
  }
  event.preventDefault()
  event.stopPropagation()
  dragPin = pin
  window.addEventListener('pointermove', onPinPointerMove)
  window.addEventListener('pointerup', onPinPointerUp, { once: true })
}

function onPinPointerMove(event: PointerEvent): void {
  if (!dragPin) {
    return
  }
  const fraction = fractionFromEvent(event)
  if (!fraction) {
    return
  }
  // Optimistic local move for smooth dragging.
  dragPin.pos_x = fraction.x
  dragPin.pos_y = fraction.y
}

async function onPinPointerUp(event: PointerEvent): Promise<void> {
  window.removeEventListener('pointermove', onPinPointerMove)
  const pin = dragPin
  dragPin = null
  if (!pin) {
    return
  }
  const fraction = fractionFromEvent(event) ?? { x: pin.pos_x, y: pin.pos_y }
  await savePlacement(pin.device_uuid, fraction.x, fraction.y, pin.label)
}

function startEdit(): void {
  if (!detail.value) {
    return
  }
  editName.value = detail.value.name
  editDescription.value = detail.value.description ?? ''
  editing.value = true
}

async function saveEdit(): Promise<void> {
  if (!detail.value || !editName.value) {
    return
  }
  savingEdit.value = true
  error.value = ''
  try {
    const updated = await api.request<ObjectListItem>(`/objects/${objectUuid.value}`, {
      method: 'PATCH',
      body: { name: editName.value, description: editDescription.value || null }
    })
    detail.value = { ...detail.value, name: updated.name, description: updated.description }
    editing.value = false
  } catch (caught) {
    error.value = getApiRequestErrorMessage(caught, 'Не удалось сохранить объект.')
  } finally {
    savingEdit.value = false
  }
}

async function deleteObject(): Promise<void> {
  if (!detail.value || !window.confirm(`Удалить объект «${detail.value.name}» со всеми помещениями?`)) {
    return
  }
  busy.value = true
  try {
    await api.request(`/objects/${objectUuid.value}`, { method: 'DELETE' })
    await navigateTo('/objects')
  } catch (caught) {
    error.value = getApiRequestErrorMessage(caught, 'Не удалось удалить объект.')
  } finally {
    busy.value = false
  }
}

// ── Rendering helpers ────────────────────────────────────────────────────────
function pinStyle(pin: PlacementRead): Record<string, string> {
  return { left: `${pin.pos_x * 100}%`, top: `${pin.pos_y * 100}%` }
}

function pinClasses(pin: PlacementRead): string {
  if (pin.device_uuid === highlightedDeviceUuid.value) {
    return 'border-red-300 bg-red-500 animate-pulse ring-4 ring-red-400/40'
  }
  return 'border-brand/70 bg-brand/80'
}

function pinIcon(pin: PlacementRead) {
  if (pin.device_type === 'WaterLeakSensor') return Droplets
  if (pin.device_type === 'ImpactDetector') return AlertTriangle
  return Cpu
}

function pinTitle(pin: PlacementRead): string {
  return pin.label ? `${pin.device_name} · ${pin.label}` : (pin.device_name ?? '')
}

function placedHint(device: PlaceableDevice): string {
  if (device.placed_room_name) {
    return ` — ${device.placed_object_name ?? ''} / ${device.placed_room_name}`
  }
  return ''
}

function highlightDevice(deviceUuid: string, roomUuid?: string): void {
  if (roomUuid && roomUuid !== selectedRoomUuid.value) {
    void selectRoom(roomUuid)
  }
  highlightedDeviceUuid.value = deviceUuid
  if (highlightTimer) {
    clearTimeout(highlightTimer)
  }
  highlightTimer = setTimeout(() => {
    highlightedDeviceUuid.value = null
  }, 8_000)
}

// React to a live alert that concerns this object.
watch(notifications.lastEvent, (event) => {
  if (!event || !detail.value) {
    return
  }
  if (event.location && event.location.object_uuid === objectUuid.value) {
    highlightDevice(event.device_uuid, event.location.room_uuid)
    void loadDetail(true)
  } else if (detail.value.rooms.some((room) => room.placements.some((p) => p.device_uuid === event.device_uuid))) {
    highlightDevice(event.device_uuid)
  }
})

usePolling(() => Promise.all([loadDetail(true), loadDevices(true)]), 15_000)

onMounted(async () => {
  await reloadAll()
  const alertDevice = route.query.alert ? String(route.query.alert) : null
  if (alertDevice && detail.value) {
    const room = detail.value.rooms.find((r) => r.placements.some((p) => p.device_uuid === alertDevice))
    highlightDevice(alertDevice, room?.uuid)
  }
})

onBeforeUnmount(() => {
  window.removeEventListener('pointermove', onPinPointerMove)
  window.removeEventListener('pointermove', onStagePointerMove)
  window.removeEventListener('pointerup', onStagePointerUp)
  window.removeEventListener('pointercancel', onStagePointerUp)
  revokePlan()
  if (highlightTimer) {
    clearTimeout(highlightTimer)
  }
})
</script>

<style scoped>
.plan-grid {
  background-color: #0d1117;
  background-image:
    linear-gradient(rgba(255, 255, 255, 0.06) 1px, transparent 1px),
    linear-gradient(90deg, rgba(255, 255, 255, 0.06) 1px, transparent 1px);
  background-size: 32px 32px;
}
</style>
