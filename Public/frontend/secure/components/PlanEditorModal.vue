<template>
  <Teleport to="body">
    <div class="fixed inset-0 z-50 grid place-items-center bg-black/70 p-4" @pointerdown.self="emit('close')">
      <div class="panel w-full max-w-2xl p-4">
        <div class="mb-3 flex items-center justify-between">
          <h3 class="text-lg font-semibold text-white">Редактор плана</h3>
          <button class="rounded p-1 text-slate-400 hover:text-white" type="button" @click="emit('close')">
            <X class="h-5 w-5" />
          </button>
        </div>

<<<<<<< HEAD
        <!-- Crop frame (aspect = uploaded image by default) -->
        <div
          ref="frameEl"
          class="relative mx-auto block max-h-[56vh] w-full max-w-[680px] overflow-hidden rounded-lg border border-white/10 bg-[#0d1117] touch-none select-none"
          :style="{ aspectRatio: String(frameAspect) }"
=======
        <!-- Crop frame (16:9) -->
        <div
          ref="frameEl"
          class="relative mx-auto aspect-[16/9] w-full overflow-hidden rounded-lg border border-white/10 bg-[#0d1117] touch-none select-none"
>>>>>>> 985b727c76671b46a8e67e8ec8ca1e1b098a56a4
          @pointerdown="onPointerDown"
          @wheel.prevent="onWheel"
        >
          <img
            v-if="objectUrl"
            ref="imgEl"
            :src="objectUrl"
            class="pointer-events-none absolute left-1/2 top-1/2 max-w-none origin-center select-none"
            :style="imgStyle"
            draggable="false"
            alt="Загруженный план"
            @load="onImageLoad"
          />
          <!-- Crop guides -->
          <div class="pointer-events-none absolute inset-0 grid grid-cols-3 grid-rows-3">
            <div v-for="n in 9" :key="n" class="border border-white/10"></div>
          </div>
        </div>

        <!-- Controls -->
        <div class="mt-4 space-y-3">
          <div class="flex flex-wrap items-center gap-2">
<<<<<<< HEAD
            <span class="text-xs text-slate-400">Соотношение:</span>
            <button
              v-for="opt in aspectOptions"
              :key="opt.key"
              class="rounded-md border px-2.5 py-1 text-xs font-semibold transition"
              :class="selectedAspect === opt.key ? 'border-brand/40 bg-brand/15 text-brand' : 'border-white/10 text-slate-300 hover:bg-white/5'"
              type="button"
              @click="selectedAspect = opt.key"
            >
              {{ opt.label }}
            </button>
          </div>

          <div class="flex flex-wrap items-center gap-2">
=======
>>>>>>> 985b727c76671b46a8e67e8ec8ca1e1b098a56a4
            <button class="btn-secondary px-3 py-1.5 text-xs" type="button" @click="rotate(-90)">
              <RotateCcw class="h-4 w-4" />
              Влево
            </button>
            <button class="btn-secondary px-3 py-1.5 text-xs" type="button" @click="rotate(90)">
              <RotateCw class="h-4 w-4" />
              Вправо
            </button>
            <button class="btn-secondary px-3 py-1.5 text-xs" type="button" @click="reset">
              Сброс
            </button>
            <span class="ml-auto text-xs text-slate-400">Перетаскивайте изображение, колесо/пинч — масштаб</span>
          </div>

          <label class="flex items-center gap-3">
            <ZoomIn class="h-4 w-4 text-slate-400" />
            <input
              v-model.number="zoom"
              class="w-full"
              type="range"
              min="1"
              max="5"
              step="0.01"
              @input="clampPan"
            />
          </label>

          <div class="flex justify-end gap-2">
            <button class="btn-secondary" type="button" @click="emit('close')">Отмена</button>
            <button class="btn-primary" type="button" :disabled="!ready || exporting" @click="confirm">
              <Check class="h-4 w-4" />
              Применить
            </button>
          </div>
        </div>
      </div>
    </div>
  </Teleport>
</template>

<script setup lang="ts">
import { Check, RotateCcw, RotateCw, X, ZoomIn } from 'lucide-vue-next'

const props = defineProps<{ file: File }>()
const emit = defineEmits<{ (e: 'confirm', blob: Blob): void; (e: 'close'): void }>()

const frameEl = ref<HTMLElement | null>(null)
const imgEl = ref<HTMLImageElement | null>(null)
const objectUrl = ref<string | null>(null)

<<<<<<< HEAD
type AspectKey = 'orig' | '1' | '4-3' | '3-4' | '16-9' | '9-16'

const aspectOptions: { key: AspectKey; label: string }[] = [
  { key: 'orig', label: 'Исходное' },
  { key: '1', label: '1:1' },
  { key: '4-3', label: '4:3' },
  { key: '3-4', label: '3:4' },
  { key: '16-9', label: '16:9' },
  { key: '9-16', label: '9:16' }
]
const ASPECT_VALUES: Record<Exclude<AspectKey, 'orig'>, number> = {
  '1': 1,
  '4-3': 4 / 3,
  '3-4': 3 / 4,
  '16-9': 16 / 9,
  '9-16': 9 / 16
}
const selectedAspect = ref<AspectKey>('orig')

=======
>>>>>>> 985b727c76671b46a8e67e8ec8ca1e1b098a56a4
const naturalW = ref(0)
const naturalH = ref(0)
const rotation = ref(0)
const zoom = ref(1)
const panX = ref(0)
const panY = ref(0)
const frameW = ref(0)
const frameH = ref(0)
const ready = ref(false)
const exporting = ref(false)

let resizeObserver: ResizeObserver | null = null
const pointers = new Map<number, { x: number; y: number }>()
let lastPan: { x: number; y: number } | null = null
let pinchStartDist = 0
let pinchStartZoom = 1

<<<<<<< HEAD
// Crop frame aspect ratio (width / height). "Исходное" = the uploaded image's own ratio.
const frameAspect = computed(() => {
  if (selectedAspect.value === 'orig') {
    return naturalW.value && naturalH.value ? naturalW.value / naturalH.value : 16 / 9
  }
  return ASPECT_VALUES[selectedAspect.value]
})

=======
>>>>>>> 985b727c76671b46a8e67e8ec8ca1e1b098a56a4
// Effective on-screen dimensions of the image after rotation (90/270 swap w/h).
const rotatedW = computed(() => (rotation.value % 180 === 0 ? naturalW.value : naturalH.value))
const rotatedH = computed(() => (rotation.value % 180 === 0 ? naturalH.value : naturalW.value))

// Base scale so the (rotated) image covers the frame; user zoom multiplies it.
const baseFit = computed(() => {
  if (!rotatedW.value || !rotatedH.value || !frameW.value || !frameH.value) {
    return 1
  }
  return Math.max(frameW.value / rotatedW.value, frameH.value / rotatedH.value)
})
const effScale = computed(() => baseFit.value * zoom.value)

const imgStyle = computed(() => ({
  width: `${naturalW.value}px`,
  height: `${naturalH.value}px`,
  marginLeft: `${-naturalW.value / 2}px`,
  marginTop: `${-naturalH.value / 2}px`,
  transform: `translate(${panX.value}px, ${panY.value}px) scale(${effScale.value}) rotate(${rotation.value}deg)`
}))

function measureFrame(): void {
  const el = frameEl.value
  if (el) {
    frameW.value = el.clientWidth
    frameH.value = el.clientHeight
    clampPan()
  }
}

function onImageLoad(): void {
  const el = imgEl.value
  if (!el) {
    return
  }
  naturalW.value = el.naturalWidth
  naturalH.value = el.naturalHeight
<<<<<<< HEAD
  reset()
  ready.value = true
  void nextTick(() => measureFrame())
}

// Re-measure when the crop aspect changes (frame height changes with it).
watch(frameAspect, () => {
  void nextTick(() => measureFrame())
})

=======
  measureFrame()
  reset()
  ready.value = true
}

>>>>>>> 985b727c76671b46a8e67e8ec8ca1e1b098a56a4
function reset(): void {
  rotation.value = 0
  zoom.value = 1
  panX.value = 0
  panY.value = 0
}

function rotate(delta: number): void {
  rotation.value = (rotation.value + delta + 360) % 360
  clampPan()
}

function clampPan(): void {
  const scaledW = rotatedW.value * effScale.value
  const scaledH = rotatedH.value * effScale.value
  const maxX = Math.max(0, (scaledW - frameW.value) / 2)
  const maxY = Math.max(0, (scaledH - frameH.value) / 2)
  panX.value = Math.min(maxX, Math.max(-maxX, panX.value))
  panY.value = Math.min(maxY, Math.max(-maxY, panY.value))
}

function distance(a: { x: number; y: number }, b: { x: number; y: number }): number {
  return Math.hypot(a.x - b.x, a.y - b.y)
}

function onPointerDown(event: PointerEvent): void {
  ;(event.target as HTMLElement).setPointerCapture?.(event.pointerId)
  pointers.set(event.pointerId, { x: event.clientX, y: event.clientY })
  if (pointers.size === 1) {
    lastPan = { x: event.clientX, y: event.clientY }
  } else if (pointers.size === 2) {
    const [a, b] = [...pointers.values()]
    pinchStartDist = distance(a, b)
    pinchStartZoom = zoom.value
    lastPan = null
  }
  window.addEventListener('pointermove', onPointerMove)
  window.addEventListener('pointerup', onPointerUp)
  window.addEventListener('pointercancel', onPointerUp)
}

function onPointerMove(event: PointerEvent): void {
  if (!pointers.has(event.pointerId)) {
    return
  }
  pointers.set(event.pointerId, { x: event.clientX, y: event.clientY })

  if (pointers.size >= 2 && pinchStartDist > 0) {
    const [a, b] = [...pointers.values()]
    const ratio = distance(a, b) / pinchStartDist
    zoom.value = Math.min(5, Math.max(1, pinchStartZoom * ratio))
    clampPan()
    return
  }

  if (lastPan) {
    panX.value += event.clientX - lastPan.x
    panY.value += event.clientY - lastPan.y
    lastPan = { x: event.clientX, y: event.clientY }
    clampPan()
  }
}

function onPointerUp(event: PointerEvent): void {
  pointers.delete(event.pointerId)
  if (pointers.size === 1) {
    const remaining = [...pointers.values()][0]
    lastPan = { x: remaining.x, y: remaining.y }
    pinchStartDist = 0
  } else if (pointers.size === 0) {
    lastPan = null
    pinchStartDist = 0
    window.removeEventListener('pointermove', onPointerMove)
    window.removeEventListener('pointerup', onPointerUp)
    window.removeEventListener('pointercancel', onPointerUp)
  }
}

function onWheel(event: WheelEvent): void {
  const factor = event.deltaY < 0 ? 1.1 : 0.9
  zoom.value = Math.min(5, Math.max(1, zoom.value * factor))
  clampPan()
}

async function confirm(): Promise<void> {
  const img = imgEl.value
  if (!img || !ready.value) {
    return
  }
  exporting.value = true
  try {
<<<<<<< HEAD
    const longSide = 1600
    let outW: number
    let outH: number
    if (frameW.value >= frameH.value) {
      outW = longSide
      outH = Math.round((longSide * frameH.value) / frameW.value)
    } else {
      outH = longSide
      outW = Math.round((longSide * frameW.value) / frameH.value)
    }
=======
    const outW = 1280
    const outH = Math.round((outW * frameH.value) / frameW.value)
>>>>>>> 985b727c76671b46a8e67e8ec8ca1e1b098a56a4
    const k = outW / frameW.value
    const canvas = document.createElement('canvas')
    canvas.width = outW
    canvas.height = outH
    const ctx = canvas.getContext('2d')
    if (!ctx) {
      return
    }
    ctx.fillStyle = '#0d1117'
    ctx.fillRect(0, 0, outW, outH)
    // Mirror the on-screen transform: translate (center + pan) → scale → rotate → draw centered.
    ctx.translate(outW / 2 + panX.value * k, outH / 2 + panY.value * k)
    ctx.scale(effScale.value * k, effScale.value * k)
    ctx.rotate((rotation.value * Math.PI) / 180)
    ctx.drawImage(img, -naturalW.value / 2, -naturalH.value / 2, naturalW.value, naturalH.value)

    const blob = await new Promise<Blob | null>((resolve) =>
      canvas.toBlob(resolve, 'image/jpeg', 0.9)
    )
    if (blob) {
      emit('confirm', blob)
    }
  } finally {
    exporting.value = false
  }
}

onMounted(() => {
  objectUrl.value = URL.createObjectURL(props.file)
  if (typeof ResizeObserver !== 'undefined' && frameEl.value) {
    resizeObserver = new ResizeObserver(() => measureFrame())
    resizeObserver.observe(frameEl.value)
  }
})

onBeforeUnmount(() => {
  if (objectUrl.value) {
    URL.revokeObjectURL(objectUrl.value)
  }
  resizeObserver?.disconnect()
  window.removeEventListener('pointermove', onPointerMove)
  window.removeEventListener('pointerup', onPointerUp)
  window.removeEventListener('pointercancel', onPointerUp)
})
</script>
