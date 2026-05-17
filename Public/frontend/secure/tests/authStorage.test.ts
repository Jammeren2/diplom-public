import { describe, expect, it } from 'vitest'
import type { UserAuthResponse } from '~/types/api'
import {
  AUTH_STORAGE_KEY,
  buildStoredAuth,
  clearStoredAuth,
  loadStoredAuth,
  saveStoredAuth,
  shouldRefreshAccess
} from '~/utils/authStorage'

describe('auth storage', () => {
  it('stores, restores, and clears session state', () => {
    const storage = createStorage()
    const session = buildStoredAuth(authPayload(), 1_000)

    saveStoredAuth(storage, session)
    expect(storage.getItem(AUTH_STORAGE_KEY)).toContain('access-token')
    expect(loadStoredAuth(storage)).toEqual(session)

    clearStoredAuth(storage)
    expect(loadStoredAuth(storage)).toBeNull()
  })

  it('detects access token refresh window', () => {
    const session = buildStoredAuth(authPayload({ access_expires_in: 60 }), 1_000)

    expect(shouldRefreshAccess(session, 50_000, 10_000)).toBe(false)
    expect(shouldRefreshAccess(session, 51_000, 10_000)).toBe(true)
  })
})

function createStorage(): Pick<Storage, 'getItem' | 'setItem' | 'removeItem'> {
  const values = new Map<string, string>()
  return {
    getItem: (key) => values.get(key) ?? null,
    setItem: (key, value) => values.set(key, value),
    removeItem: (key) => values.delete(key)
  }
}

function authPayload(overrides: Partial<UserAuthResponse> = {}): UserAuthResponse {
  return {
    session_uuid: 'session-uuid',
    access_token: 'access-token',
    refresh_token: 'refresh-token',
    token_type: 'bearer',
    access_expires_in: 60,
    refresh_expires_in: 3600,
    user: {
      uuid: 'user-uuid',
      username: 'operator',
      role: 'operator',
      is_active: true,
      created_at: '2026-05-16T00:00:00Z'
    },
    ...overrides
  }
}
