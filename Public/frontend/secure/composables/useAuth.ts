import type { UserAuthResponse, UserRead } from '~/types/api'
import type { StoredAuth } from '~/types/auth'
import {
  ACCESS_REFRESH_SAFETY_MS,
  buildStoredAuth,
  clearStoredAuth,
  isRefreshAlive,
  loadStoredAuth,
  replaceUser,
  saveStoredAuth,
  shouldRefreshAccess
} from '~/utils/authStorage'
import { applyTheme, isTheme, loadStoredTheme, saveStoredTheme, type ThemeName } from '~/utils/theme'

let refreshTimer: ReturnType<typeof setTimeout> | null = null

export function useAuth() {
  const session = useState<StoredAuth | null>('auth-session', () => null)
  const initialized = useState<boolean>('auth-initialized', () => false)
  const pending = useState<boolean>('auth-pending', () => false)
  const themeState = useState<ThemeName>('theme', () => loadStoredTheme())
  const client = useApiClient()

  function syncThemeFromUser(user: { theme?: string } | null | undefined): void {
    if (user && isTheme(user.theme)) {
      applyTheme(user.theme)
      saveStoredTheme(user.theme)
      themeState.value = user.theme
    }
  }

  const isAuthenticated = computed(() => Boolean(session.value && isRefreshAlive(session.value)))
  const user = computed(() => session.value?.user ?? null)
  const accessExpiresAt = computed(() => session.value?.accessExpiresAt ?? null)

  function restoreSession(): void {
    if (!process.client) {
      return
    }

    if (initialized.value && session.value && isRefreshAlive(session.value)) {
      return
    }

    initialized.value = true
    const restored = loadStoredAuth(window.localStorage)
    if (!restored || !isRefreshAlive(restored)) {
      clearSession()
      return
    }

    session.value = restored
    syncThemeFromUser(restored.user)
    if (shouldRefreshAccess(restored)) {
      void refreshAccess()
    } else {
      scheduleRefresh()
    }
  }

  async function login(username: string, password: string): Promise<void> {
    pending.value = true
    try {
      const payload = await client.request<UserAuthResponse>('/auth/login', {
        method: 'POST',
        auth: false,
        body: { username, password }
      })
      setSession(payload)
    } finally {
      pending.value = false
    }
  }

  async function register(username: string, password: string): Promise<void> {
    pending.value = true
    try {
      const payload = await client.request<UserAuthResponse>('/auth/register', {
        method: 'POST',
        auth: false,
        body: { username, password }
      })
      setSession(payload)
    } finally {
      pending.value = false
    }
  }

  async function refreshAccess(): Promise<boolean> {
    if (!session.value || !isRefreshAlive(session.value)) {
      clearSession()
      return false
    }

    const refreshed = await client.refresh()
    if (!refreshed) {
      clearSession()
      return false
    }

    scheduleRefresh()
    return true
  }

  async function loadCurrentUser(): Promise<void> {
    if (!session.value) {
      return
    }

    const currentUser = await client.request<UserRead>('/auth/me')
    session.value = replaceUser(session.value, currentUser)
    syncThemeFromUser(currentUser)
    if (process.client) {
      saveStoredAuth(window.localStorage, session.value)
    }
  }

  async function logout(): Promise<void> {
    const refreshToken = session.value?.refreshToken
    if (refreshToken) {
      try {
        await client.request('/auth/logout', {
          method: 'POST',
          auth: false,
          body: { refresh_token: refreshToken }
        })
      } catch {
        // Local logout must still clear stale tokens if the backend rejects the token.
      }
    }

    clearSession()
    await navigateTo('/login')
  }

  function setSession(payload: UserAuthResponse): void {
    session.value = buildStoredAuth(payload)
    syncThemeFromUser(payload.user)
    if (process.client) {
      saveStoredAuth(window.localStorage, session.value)
    }
    scheduleRefresh()
  }

  function clearSession(): void {
    clearRefreshTimer()
    session.value = null
    if (process.client) {
      clearStoredAuth(window.localStorage)
    }
  }

  function scheduleRefresh(): void {
    if (!process.client || !session.value) {
      return
    }

    clearRefreshTimer()
    const delay = Math.max(0, session.value.accessExpiresAt - Date.now() - ACCESS_REFRESH_SAFETY_MS)
    refreshTimer = setTimeout(() => {
      void refreshAccess()
    }, delay)
  }

  function clearRefreshTimer(): void {
    if (refreshTimer) {
      clearTimeout(refreshTimer)
      refreshTimer = null
    }
  }

  return {
    session,
    initialized,
    pending,
    isAuthenticated,
    user,
    accessExpiresAt,
    restoreSession,
    login,
    register,
    refreshAccess,
    loadCurrentUser,
    logout,
    clearSession
  }
}
