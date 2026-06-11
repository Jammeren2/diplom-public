import type { AlertLocation, AlertMessage } from '~/types/api'
import type { StoredAuth } from '~/types/auth'

export interface AlertToast {
  id: number
  kind: 'impact' | 'leak' | 'motion'
  deviceUuid: string
  deviceName: string
  severity: string
  description: string
  location: AlertLocation | null
  at: string
}

const TOAST_TTL_MS = 9_000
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
  const toasts = useState<AlertToast[]>('alert-toasts', () => [])
  // Latest alert frame received over the socket. Pages watch this to refresh their
  // data instantly when an alert lands, instead of waiting for the next poll tick.
  const lastEvent = useState<AlertMessage | null>('alert-last-event', () => null)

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

  function pushToast(message: AlertMessage): void {
    const id = ++toastSeq
    const toast: AlertToast = {
      id,
      kind: message.kind === 'leak' ? 'leak' : message.kind === 'motion' ? 'motion' : 'impact',
      deviceUuid: message.device_uuid ?? '',
      deviceName: message.device_name ?? 'Устройство',
      severity: message.severity ?? '',
      description: message.description ?? 'Тревога',
      location: message.location ?? null,
      at: message.at ?? new Date().toISOString()
    }

    toasts.value = [toast, ...toasts.value].slice(0, 6)
    setTimeout(() => dismiss(id), TOAST_TTL_MS)
    playAlert(isCritical(toast))
  }

  function isCritical(toast: AlertToast): boolean {
    return toast.kind === 'leak' || toast.severity === 'strong' || toast.severity === 'alarm'
  }

  function playAlert(critical: boolean): void {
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
      const beeps = critical ? [880, 1320] : [660]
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
        const message = JSON.parse(event.data) as AlertMessage
        if (message.type === 'alert') {
          lastEvent.value = message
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
    lastEvent,
    connect,
    disconnect,
    dismiss
  }
}
