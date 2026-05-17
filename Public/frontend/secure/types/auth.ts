import type { UserRead } from './api'

export interface StoredAuth {
  accessToken: string
  refreshToken: string
  sessionUuid: string
  user: UserRead
  accessExpiresAt: number
  refreshExpiresAt: number
}
