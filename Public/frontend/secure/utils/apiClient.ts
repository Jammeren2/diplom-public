import type { ApiEnvelope, TokenBundleResponse } from '~/types/api'

type HttpMethod = 'GET' | 'POST' | 'PUT' | 'PATCH' | 'DELETE'
type FetchLike = (input: string, init?: RequestInit) => Promise<Response>

const defaultFetch: FetchLike = (input, init) => globalThis.fetch(input, init)

export interface ApiClientOptions {
  apiBase: string
  backendBase: string
  fetcher?: FetchLike
  getAccessToken?: () => string | null | undefined
  getRefreshToken?: () => string | null | undefined
  getAccessExpiresAt?: () => number | null | undefined
  accessRefreshSafetyMs?: number
  onTokenBundle?: (payload: TokenBundleResponse) => void
  onUnauthorized?: () => void
}

export interface ApiRequestOptions {
  method?: HttpMethod
  body?: unknown
  auth?: boolean
  retryOnUnauthorized?: boolean
  base?: 'api' | 'backend'
  query?: Record<string, string | number | boolean | null | undefined>
}

export class ApiRequestError extends Error {
  statusCode: number
  payload: unknown

  constructor(message: string, statusCode: number, payload?: unknown) {
    super(message)
    this.name = 'ApiRequestError'
    this.statusCode = statusCode
    this.payload = payload
  }
}

export function isApiRequestError(error: unknown): error is ApiRequestError {
  if (error instanceof ApiRequestError) {
    return true
  }

  return Boolean(
    error &&
      typeof error === 'object' &&
      (error as { name?: unknown }).name === 'ApiRequestError' &&
      typeof (error as { statusCode?: unknown }).statusCode === 'number' &&
      typeof (error as { message?: unknown }).message === 'string'
  )
}

export function getApiRequestErrorMessage(error: unknown, fallback: string): string {
  if (isApiRequestError(error)) {
    return error.message
  }

  if (error instanceof Error && error.message) {
    return error.message
  }

  return fallback
}

export class ApiClient {
  private apiBase: string
  private backendBase: string
  private fetcher: FetchLike
  private getAccessToken: () => string | null | undefined
  private getRefreshToken: () => string | null | undefined
  private getAccessExpiresAt: () => number | null | undefined
  private accessRefreshSafetyMs: number
  private onTokenBundle?: (payload: TokenBundleResponse) => void
  private onUnauthorized?: () => void
  private refreshPromise: Promise<boolean> | null = null

  constructor(options: ApiClientOptions) {
    this.apiBase = normalizeApiBase(options.apiBase)
    this.backendBase = trimTrailingSlash(options.backendBase)
    this.fetcher = options.fetcher ?? defaultFetch
    this.getAccessToken = options.getAccessToken ?? (() => null)
    this.getRefreshToken = options.getRefreshToken ?? (() => null)
    this.getAccessExpiresAt = options.getAccessExpiresAt ?? (() => null)
    this.accessRefreshSafetyMs = options.accessRefreshSafetyMs ?? 10_000
    this.onTokenBundle = options.onTokenBundle
    this.onUnauthorized = options.onUnauthorized
  }

  async request<T>(path: string, options: ApiRequestOptions = {}): Promise<T> {
    const auth = options.auth ?? true
    const retryOnUnauthorized = options.retryOnUnauthorized ?? true

    if (auth && retryOnUnauthorized && this.shouldRefreshBeforeRequest()) {
      await this.refresh()
    }

    const requestUrl = this.safeBuildUrl(path, options)
    const response = await this.safeFetch(requestUrl, {
      method: options.method ?? 'GET',
      headers: this.buildHeaders(auth, options.body),
      body: options.body === undefined ? undefined : JSON.stringify(options.body)
    })

    if (response.status === 401 && auth && retryOnUnauthorized) {
      const refreshed = await this.refresh()
      if (refreshed) {
        return this.request<T>(path, {
          ...options,
          retryOnUnauthorized: false
        })
      }

      this.onUnauthorized?.()
    }

    const envelope = await parseEnvelope<T>(response)
    if (!response.ok || envelope.status === 'error') {
      throw new ApiRequestError(envelope.message || 'API request failed', response.status, envelope.data)
    }

    return envelope.data as T
  }

  async requestForm<T>(path: string, formData: FormData, method: HttpMethod = 'POST'): Promise<T> {
    if (this.shouldRefreshBeforeRequest()) {
      await this.refresh()
    }

    const requestUrl = this.safeBuildUrl(path, {})
    // No Content-Type header: the browser sets multipart/form-data with the boundary.
    const headers: Record<string, string> = { Accept: 'application/json' }
    const accessToken = this.getAccessToken()
    if (accessToken) {
      headers.Authorization = `Bearer ${accessToken}`
    }

    let response = await this.safeFetch(requestUrl, { method, headers, body: formData })
    if (response.status === 401) {
      const refreshed = await this.refresh()
      if (refreshed) {
        const retryToken = this.getAccessToken()
        if (retryToken) {
          headers.Authorization = `Bearer ${retryToken}`
        }
        response = await this.safeFetch(requestUrl, { method, headers, body: formData })
      } else {
        this.onUnauthorized?.()
      }
    }

    const envelope = await parseEnvelope<T>(response)
    if (!response.ok || envelope.status === 'error') {
      throw new ApiRequestError(envelope.message || 'API request failed', response.status, envelope.data)
    }
    return envelope.data as T
  }

  async fetchBlobUrl(path: string): Promise<string> {
    if (this.shouldRefreshBeforeRequest()) {
      await this.refresh()
    }
    const requestUrl = this.safeBuildUrl(path, {})
    const response = await this.safeFetch(requestUrl, {
      method: 'GET',
      headers: this.buildHeaders(true, undefined)
    })
    if (!response.ok) {
      throw new ApiRequestError(`Загрузка файла не удалась: ${response.statusText}`, response.status)
    }
    const blob = await response.blob()
    return URL.createObjectURL(blob)
  }

  async refresh(): Promise<boolean> {
    if (this.refreshPromise) {
      return this.refreshPromise
    }

    const refreshToken = this.getRefreshToken()
    if (!refreshToken) {
      return false
    }

    this.refreshPromise = this.request<TokenBundleResponse>('/auth/refresh', {
      method: 'POST',
      auth: false,
      retryOnUnauthorized: false,
      body: {
        refresh_token: refreshToken
      }
    })
      .then((payload) => {
        this.onTokenBundle?.(payload)
        return true
      })
      .catch(() => false)
      .finally(() => {
        this.refreshPromise = null
      })

    return this.refreshPromise
  }

  private buildUrl(path: string, options: ApiRequestOptions): string {
    const base = resolveBaseUrl(options.base === 'backend' ? `${this.backendBase}/` : `${this.apiBase}/`)
    const normalizedPath = /^https?:\/\//i.test(path)
      ? path
      : path === '/'
        ? ''
        : path.replace(/^\/+/, '')
    const url = new URL(normalizedPath, base)

    for (const [key, value] of Object.entries(options.query ?? {})) {
      if (value !== null && value !== undefined) {
        url.searchParams.set(key, String(value))
      }
    }

    return url.toString()
  }

  private buildHeaders(auth: boolean, body: unknown): HeadersInit {
    const headers: Record<string, string> = {
      Accept: 'application/json'
    }

    if (body !== undefined) {
      headers['Content-Type'] = 'application/json'
    }

    const accessToken = this.getAccessToken()
    if (auth && accessToken) {
      headers.Authorization = `Bearer ${accessToken}`
    }

    return headers
  }

  private shouldRefreshBeforeRequest(): boolean {
    const accessExpiresAt = this.getAccessExpiresAt()
    return Boolean(
      accessExpiresAt &&
        accessExpiresAt - Date.now() <= this.accessRefreshSafetyMs &&
        this.getRefreshToken()
    )
  }

  private safeBuildUrl(path: string, options: ApiRequestOptions): string {
    try {
      return this.buildUrl(path, options)
    } catch (error) {
      throw new ApiRequestError(
        'Invalid API URL. Check NUXT_PUBLIC_API_BASE and NUXT_PUBLIC_BACKEND_BASE.',
        0,
        {
          path,
          message: error instanceof Error ? error.message : String(error)
        }
      )
    }
  }

  private async safeFetch(input: string, init: RequestInit): Promise<Response> {
    try {
      return await this.fetcher(input, init)
    } catch (error) {
      const message = error instanceof Error ? error.message : String(error)
      throw new ApiRequestError(
        `Unable to reach API at ${input}. ${message}`,
        0,
        {
          url: input,
          message
        }
      )
    }
  }
}

async function parseEnvelope<T>(response: Response): Promise<ApiEnvelope<T>> {
  try {
    return (await response.json()) as ApiEnvelope<T>
  } catch {
    return {
      status: response.ok ? 'ok' : 'error',
      message: response.statusText || 'Unexpected response',
      data: null
    }
  }
}

function trimTrailingSlash(value: string): string {
  return value.trim().replace(/\/+$/, '')
}

function normalizeApiBase(value: string): string {
  const trimmed = trimTrailingSlash(value)
  if (!trimmed) {
    return '/api/v1'
  }

  const absoluteValue = isAbsoluteHttpUrl(trimmed)
    ? trimmed
    : looksLikeDomain(trimmed)
      ? `https://${trimmed}`
      : null

  if (!absoluteValue) {
    return normalizeApiPath(trimmed)
  }

  try {
    const url = new URL(absoluteValue)
    url.pathname = normalizeApiPath(url.pathname)
    url.search = ''
    url.hash = ''

    return trimTrailingSlash(url.toString())
  } catch {
    return trimmed
  }
}

function resolveBaseUrl(value: string): string {
  if (isAbsoluteHttpUrl(value)) {
    return value
  }

  const origin = typeof window === 'undefined' ? 'http://localhost' : window.location.origin
  return new URL(value, `${origin}/`).toString()
}

function isAbsoluteHttpUrl(value: string): boolean {
  return /^https?:\/\//i.test(value)
}

function looksLikeDomain(value: string): boolean {
  return /^[\w.-]+\.[a-z]{2,}(?::\d+)?(?:\/.*)?$/i.test(value)
}

function normalizeApiPath(path: string): string {
  const trimmedPath = trimTrailingSlash(path)
  const normalizedPath = trimmedPath.startsWith('/') ? trimmedPath : `/${trimmedPath}`
  const pointsToDocs =
    normalizedPath === '/' ||
    normalizedPath === '/docs' ||
    normalizedPath === '/redoc' ||
    normalizedPath === '/openapi.json'

  return pointsToDocs ? '/api/v1' : normalizedPath
}
