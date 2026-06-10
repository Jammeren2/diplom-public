import type { StoredAuth } from '~/types/auth'

export interface ImpactToast {
  id: number
  deviceUuid: string
  deviceName: string
  level: 'strong' | 'light'
  acceleration: number | null
  at: string
}

interface ImpactMessage {
  type: string
  device_uuid?: string
  device_name?: string
  level?: string
  acceleration?: number | null
  at?: string
}

const TOAST_TTL_MS = 8_000
const RECONNECT_BASE_MS = 1_000
const RECONNECT_MAX_MS = 15_000

// Module-level singletons: a user has exactly one shared browser socket regardless
// of how many components mount the composable.
let socket: WebSocket | null = null
let reconnectTimer: ReturnType<typeof setTimeout> | null = null
let reconnectAttempts = 0
let started = false
let audioContext: AudioContext | null = null
let toastSeq = 0

export function useUserNotifications() {
  const runtimeConfig = useRuntimeConfig()
  const session = useState<StoredAuth | null>('auth-session', () => null)
  const toasts = useState<ImpactToast[]>('impact-toasts', () => [])

  function buildWsUrl(token: string): string | null {
    const apiBase = String(runtimeConfig.public.apiBase || '')
    let httpBase: string
    if (/^https?:\/\//i.test(apiBase)) {
      httpBase = apiBase.replace(/\/+$/, '')
    } else if (process.client) {
      httpBase = `${window.location.origin}${apiBase.startsWith('/') ? '' : '/'}${apiBase}`.replace(/\/+$/, '')
    } else {
      return null
    }

    const wsBase = httpBase.replace(/^http/i, 'ws')
    return `${wsBase}/ws/user?token=${encodeURIComponent(token)}`
  }

  function dismiss(id: number): void {
    toasts.value = toasts.value.filter((toast) => toast.id !== id)
  }

  function pushToast(message: ImpactMessage): void {
    const id = ++toastSeq
    const toast: ImpactToast = {
      id,
      deviceUuid: message.device_uuid ?? '',
      deviceName: message.device_name ?? 'Устройство',
      level: message.level === 'strong' ? 'strong' : 'light',
      acceleration: typeof message.acceleration === 'number' ? message.acceleration : null,
      at: message.at ?? new Date().toISOString()
    }

    toasts.value = [toast, ...toasts.value].slice(0, 6)
    setTimeout(() => dismiss(id), TOAST_TTL_MS)
    playAlert(toast.level)
  }

  function playAlert(level: 'strong' | 'light'): void {
    if (!process.client) {
      return
    }

    try {
      const Ctx = window.AudioContext || (window as unknown as { webkitAudioContext?: typeof AudioContext }).webkitAudioContext
      if (!Ctx) {
        return
      }
      if (!audioContext) {
        audioContext = new Ctx()
      }
      void audioContext.resume()

      const now = audioContext.currentTime
      const beeps = level === 'strong' ? [880, 1320] : [660]
      beeps.forEach((frequency, index) => {
        const oscillator = audioContext!.createOscillator()
        const gain = audioContext!.createGain()
        const startAt = now + index * 0.18
        const stopAt = startAt + 0.15

        oscillator.type = 'square'
        oscillator.frequency.value = frequency
        gain.gain.setValueAtTime(0.0001, startAt)
        gain.gain.exponentialRampToValueAtTime(0.25, startAt + 0.01)
        gain.gain.exponentialRampToValueAtTime(0.0001, stopAt)

        oscillator.connect(gain)
        gain.connect(audioContext!.destination)
        oscillator.start(startAt)
        oscillator.stop(stopAt)
      })
    } catch {
      // Audio is best-effort; ignore autoplay/policy errors.
    }
  }

  function clearReconnectTimer(): void {
    if (reconnectTimer) {
      clearTimeout(reconnectTimer)
      reconnectTimer = null
    }
  }

  function scheduleReconnect(): void {
    if (!started || reconnectTimer) {
      return
    }
    const delay = Math.min(RECONNECT_MAX_MS, RECONNECT_BASE_MS * 2 ** reconnectAttempts)
    reconnectAttempts += 1
    reconnectTimer = setTimeout(() => {
      reconnectTimer = null
      openSocket()
    }, delay)
  }

  function openSocket(): void {
    if (!process.client || !started) {
      return
    }
    if (socket && (socket.readyState === WebSocket.OPEN || socket.readyState === WebSocket.CONNECTING)) {
      return
    }

    const token = session.value?.accessToken
    if (!token) {
      // Not authenticated yet — retry once a token appears.
      scheduleReconnect()
      return
    }

    const url = buildWsUrl(token)
    if (!url) {
      return
    }

    let ws: WebSocket
    try {
      ws = new WebSocket(url)
    } catch {
      scheduleReconnect()
      return
    }
    socket = ws

    ws.onopen = () => {
      reconnectAttempts = 0
    }

    ws.onmessage = (event) => {
      try {
        const message = JSON.parse(event.data) as ImpactMessage
        if (message.type === 'impact') {
          pushToast(message)
        }
      } catch {
        // Ignore malformed frames.
      }
    }

    ws.onclose = () => {
      if (socket === ws) {
        socket = null
      }
      scheduleReconnect()
    }

    ws.onerror = () => {
      // onclose will follow and handle reconnection.
      ws.close()
    }
  }

  function connect(): void {
    if (!process.client) {
      return
    }
    started = true
    reconnectAttempts = 0
    openSocket()
  }

  function disconnect(): void {
    started = false
    clearReconnectTimer()
    reconnectAttempts = 0
    if (socket) {
      const ws = socket
      socket = null
      ws.onclose = null
      ws.close()
    }
  }

  return {
    toasts,
    connect,
    disconnect,
    dismiss
  }
}
