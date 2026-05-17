import { ApiClient } from '~/utils/apiClient'
import {
  ACCESS_REFRESH_SAFETY_MS,
  clearStoredAuth,
  mergeTokenBundle,
  saveStoredAuth
} from '~/utils/authStorage'
import type { StoredAuth } from '~/types/auth'

export function useApiClient(): ApiClient {
  const runtimeConfig = useRuntimeConfig()
  const session = useState<StoredAuth | null>('auth-session', () => null)

  return new ApiClient({
    apiBase: String(runtimeConfig.public.apiBase),
    backendBase: String(runtimeConfig.public.backendBase),
    getAccessToken: () => session.value?.accessToken,
    getRefreshToken: () => session.value?.refreshToken,
    getAccessExpiresAt: () => session.value?.accessExpiresAt,
    accessRefreshSafetyMs: ACCESS_REFRESH_SAFETY_MS,
    onTokenBundle: (payload) => {
      if (!session.value) {
        return
      }

      session.value = mergeTokenBundle(session.value, payload)
      if (process.client) {
        saveStoredAuth(window.localStorage, session.value)
      }
    },
    onUnauthorized: () => {
      session.value = null
      if (process.client) {
        clearStoredAuth(window.localStorage)
        void navigateTo('/login')
      }
    }
  })
}
