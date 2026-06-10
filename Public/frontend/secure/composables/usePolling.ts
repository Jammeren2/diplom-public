/**
 * Background poller for live dashboards.
 *
 * Runs `callback` every `intervalMs` while the component is mounted and the tab is
 * visible. It pauses when the tab is hidden (no wasted requests in background tabs)
 * and fires once immediately when the tab becomes visible again, so returning to the
 * page shows fresh data without waiting a full interval. Overlapping runs are guarded
 * so a slow request never stacks up behind the timer.
 *
 * The callback should refresh silently (no spinners / no clobbering user state) — it
 * runs continuously under the user's feet.
 */
export function usePolling(callback: () => void | Promise<void>, intervalMs: number) {
  let timer: ReturnType<typeof setInterval> | null = null
  let inFlight = false

  async function tick(): Promise<void> {
    if (inFlight) {
      return
    }
    if (process.client && document.visibilityState === 'hidden') {
      return
    }
    inFlight = true
    try {
      await callback()
    } finally {
      inFlight = false
    }
  }

  function start(): void {
    stop()
    if (intervalMs > 0) {
      timer = setInterval(() => void tick(), intervalMs)
    }
  }

  function stop(): void {
    if (timer) {
      clearInterval(timer)
      timer = null
    }
  }

  function onVisibility(): void {
    if (document.visibilityState === 'visible') {
      void tick()
    }
  }

  onMounted(() => {
    if (!process.client) {
      return
    }
    start()
    document.addEventListener('visibilitychange', onVisibility)
  })

  onBeforeUnmount(() => {
    stop()
    if (process.client) {
      document.removeEventListener('visibilitychange', onVisibility)
    }
  })

  return { start, stop, tick }
}
