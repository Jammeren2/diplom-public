import type { TokenBundleResponse, UserAuthResponse, UserRead } from '~/types/api'
import type { StoredAuth } from '~/types/auth'

export const AUTH_STORAGE_KEY = 'diplom_dashboard_auth'
export const ACCESS_REFRESH_SAFETY_MS = 10_000

type StorageLike = Pick<Storage, 'getItem' | 'setItem' | 'removeItem'>

export function expiresAtFromNow(expiresInSeconds: number, now = Date.now()): number {
  return now + Math.max(0, expiresInSeconds) * 1000
}

export function buildStoredAuth(payload: UserAuthResponse, now = Date.now()): StoredAuth {
  return {
    accessToken: payload.access_token,
    refreshToken: payload.refresh_token,
    sessionUuid: payload.session_uuid,
    user: payload.user,
    accessExpiresAt: expiresAtFromNow(payload.access_expires_in, now),
    refreshExpiresAt: expiresAtFromNow(payload.refresh_expires_in, now)
  }
}

export function mergeTokenBundle(
  current: StoredAuth,
  payload: TokenBundleResponse,
  now = Date.now()
): StoredAuth {
  return {
    ...current,
    accessToken: payload.access_token,
    refreshToken: payload.refresh_token,
    sessionUuid: payload.session_uuid,
    accessExpiresAt: expiresAtFromNow(payload.access_expires_in, now),
    refreshExpiresAt: expiresAtFromNow(payload.refresh_expires_in, now)
  }
}

export function replaceUser(current: StoredAuth, user: UserRead): StoredAuth {
  return {
    ...current,
    user
  }
}

export function shouldRefreshAccess(
  session: StoredAuth | null,
  now = Date.now(),
  safetyMs = ACCESS_REFRESH_SAFETY_MS
): boolean {
  if (!session) {
    return false
  }

  return session.accessExpiresAt - now <= safetyMs
}

export function isRefreshAlive(session: StoredAuth | null, now = Date.now()): boolean {
  return Boolean(session && session.refreshExpiresAt > now)
}

export function loadStoredAuth(storage: StorageLike): StoredAuth | null {
  const raw = storage.getItem(AUTH_STORAGE_KEY)
  if (!raw) {
    return null
  }

  try {
    const parsed = JSON.parse(raw) as StoredAuth
    if (
      !parsed.accessToken ||
      !parsed.refreshToken ||
      !parsed.sessionUuid ||
      !parsed.user ||
      typeof parsed.accessExpiresAt !== 'number' ||
      typeof parsed.refreshExpiresAt !== 'number'
    ) {
      return null
    }

    return parsed
  } catch {
    return null
  }
}

export function saveStoredAuth(storage: StorageLike, session: StoredAuth): void {
  storage.setItem(AUTH_STORAGE_KEY, JSON.stringify(session))
}

export function clearStoredAuth(storage: StorageLike): void {
  storage.removeItem(AUTH_STORAGE_KEY)
}
