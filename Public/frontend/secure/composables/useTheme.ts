import type { StoredAuth } from '~/types/auth'
import type { UserRead } from '~/types/api'
import { saveStoredAuth } from '~/utils/authStorage'
import { applyTheme, loadStoredTheme, saveStoredTheme, THEMES, type ThemeName } from '~/utils/theme'

export function useTheme() {
  const current = useState<ThemeName>('theme', () => loadStoredTheme())
  const session = useState<StoredAuth | null>('auth-session', () => null)
  const api = useApiClient()

  function set(theme: ThemeName): void {
    current.value = theme
    applyTheme(theme)
    saveStoredTheme(theme)

    // Keep the in-memory user in sync, then persist to the backend for future sessions.
    if (session.value) {
      session.value = {
        ...session.value,
        user: { ...session.value.user, theme } as UserRead
      }
      if (process.client) {
        saveStoredAuth(window.localStorage, session.value)
      }
      void api.request('/auth/me/theme', { method: 'PATCH', body: { theme } }).catch(() => {
        // Theme is best-effort server-side; the local choice still applies this session.
      })
    }
  }

  return {
    current,
    themes: THEMES,
    set
  }
}
