import { describe, expect, it } from 'vitest'
import { ApiClient, ApiRequestError, getApiRequestErrorMessage } from '~/utils/apiClient'
import type { ApiEnvelope, TokenBundleResponse } from '~/types/api'

describe('ApiClient', () => {
  it('calls the default fetch with the global context', async () => {
    const originalFetch = globalThis.fetch
    const contexts: unknown[] = []
    const urls: string[] = []

    globalThis.fetch = async function (this: unknown, input: string | URL | Request) {
      contexts.push(this)
      urls.push(String(input))
      return jsonResponse(200, {
        status: 'ok',
        message: 'Logged in',
        data: { access_token: 'token' }
      })
    } as typeof fetch

    try {
      const client = new ApiClient({
        apiBase: 'https://diplom.example.com/api/v1',
        backendBase: 'https://diplom.example.com'
      })

      await client.request('/auth/login', {
        method: 'POST',
        auth: false,
        body: { username: 'operator', password: 'password123' }
      })

      expect(contexts[0]).toBe(globalThis)
      expect(urls[0]).toBe('https://diplom.example.com/api/v1/auth/login')
    } finally {
      globalThis.fetch = originalFetch
    }
  })

  it('unwraps ApiResponse and passes bearer token', async () => {
    const calls: RequestInit[] = []
    const client = new ApiClient({
      apiBase: 'http://api.test/api/v1',
      backendBase: 'http://api.test',
      getAccessToken: () => 'access-token',
      fetcher: async (_url, init) => {
        calls.push(init ?? {})
        return jsonResponse(200, {
          status: 'ok',
          message: 'Devices loaded',
          data: [{ uuid: 'device-uuid' }]
        })
      }
    })

    const result = await client.request<Array<{ uuid: string }>>('/devices')

    expect(result).toEqual([{ uuid: 'device-uuid' }])
    expect(calls[0].headers).toMatchObject({
      Authorization: 'Bearer access-token'
    })
  })

  it('keeps /api/v1 when endpoint paths start with a slash', async () => {
    const urls: string[] = []
    const client = new ApiClient({
      apiBase: 'https://diplom.example.com/api/v1',
      backendBase: 'https://diplom.example.com',
      fetcher: async (url) => {
        urls.push(url)
        return jsonResponse(200, {
          status: 'ok',
          message: 'Logged in',
          data: { access_token: 'token' }
        })
      }
    })

    await client.request('/auth/login', {
      method: 'POST',
      auth: false,
      body: { username: 'operator', password: 'password123' }
    })
    await client.request('/health', { auth: false, base: 'backend' })

    expect(urls).toEqual([
      'https://diplom.example.com/api/v1/auth/login',
      'https://diplom.example.com/health'
    ])
  })

  it('normalizes API docs or site root URLs to the versioned API base', async () => {
    const urls: string[] = []
    const docsClient = new ApiClient({
      apiBase: 'https://diplom.example.com/docs',
      backendBase: 'https://diplom.example.com',
      fetcher: async (url) => {
        urls.push(url)
        return jsonResponse(200, {
          status: 'ok',
          message: 'Logged in',
          data: { access_token: 'token' }
        })
      }
    })
    const rootClient = new ApiClient({
      apiBase: 'https://diplom.example.com',
      backendBase: 'https://diplom.example.com',
      fetcher: async (url) => {
        urls.push(url)
        return jsonResponse(200, {
          status: 'ok',
          message: 'Logged in',
          data: { access_token: 'token' }
        })
      }
    })
    const relativeDocsClient = new ApiClient({
      apiBase: '/docs',
      backendBase: '/',
      fetcher: async (url) => {
        urls.push(url)
        return jsonResponse(200, {
          status: 'ok',
          message: 'Registered',
          data: { access_token: 'token' }
        })
      }
    })

    await docsClient.request('/auth/login', {
      method: 'POST',
      auth: false,
      body: { username: 'operator', password: 'password123' }
    })
    await rootClient.request('/auth/me')
    await relativeDocsClient.request('/auth/register', {
      method: 'POST',
      auth: false,
      body: { username: 'operator', password: 'password123' }
    })

    expect(urls).toEqual([
      'https://diplom.example.com/api/v1/auth/login',
      'https://diplom.example.com/api/v1/auth/me',
      'http://localhost/api/v1/auth/register'
    ])
  })

  it('refreshes once on 401 and retries with a new access token', async () => {
    let accessToken = 'old-access'
    const calls: Array<{ url: string; headers: HeadersInit | undefined }> = []
    const tokenBundle: TokenBundleResponse = {
      session_uuid: 'new-session',
      access_token: 'new-access',
      refresh_token: 'new-refresh',
      token_type: 'bearer',
      access_expires_in: 60,
      refresh_expires_in: 3600
    }

    const client = new ApiClient({
      apiBase: 'http://api.test/api/v1',
      backendBase: 'http://api.test',
      getAccessToken: () => accessToken,
      getRefreshToken: () => 'refresh-token',
      onTokenBundle: (payload) => {
        accessToken = payload.access_token
      },
      fetcher: async (url, init) => {
        calls.push({ url, headers: init?.headers })

        if (calls.length === 1) {
          return jsonResponse(401, {
            status: 'error',
            message: 'Missing bearer token',
            data: null
          })
        }

        if (url.endsWith('/auth/refresh')) {
          return jsonResponse(200, {
            status: 'ok',
            message: 'Tokens refreshed',
            data: tokenBundle
          })
        }

        return jsonResponse(200, {
          status: 'ok',
          message: 'Devices loaded',
          data: [{ uuid: 'device-uuid' }]
        })
      }
    })

    const result = await client.request<Array<{ uuid: string }>>('/devices')

    expect(result).toEqual([{ uuid: 'device-uuid' }])
    expect(calls).toHaveLength(3)
    expect(calls[0].headers).toMatchObject({ Authorization: 'Bearer old-access' })
    expect(calls[1].headers).not.toMatchObject({ Authorization: expect.any(String) })
    expect(calls[2].headers).toMatchObject({ Authorization: 'Bearer new-access' })
  })

  it('pre-refreshes expired access tokens once for concurrent authenticated requests', async () => {
    let accessToken = 'old-access'
    let accessExpiresAt = Date.now() - 1_000
    let refreshCalls = 0
    const protectedHeaders: HeadersInit[] = []
    const tokenBundle: TokenBundleResponse = {
      session_uuid: 'new-session',
      access_token: 'new-access',
      refresh_token: 'new-refresh',
      token_type: 'bearer',
      access_expires_in: 60,
      refresh_expires_in: 3600
    }

    const client = new ApiClient({
      apiBase: 'http://api.test/api/v1',
      backendBase: 'http://api.test',
      getAccessToken: () => accessToken,
      getRefreshToken: () => 'refresh-token',
      getAccessExpiresAt: () => accessExpiresAt,
      onTokenBundle: (payload) => {
        accessToken = payload.access_token
        accessExpiresAt = Date.now() + payload.access_expires_in * 1000
      },
      fetcher: async (url, init) => {
        if (url.endsWith('/auth/refresh')) {
          refreshCalls += 1
          return jsonResponse(200, {
            status: 'ok',
            message: 'Tokens refreshed',
            data: tokenBundle
          })
        }

        protectedHeaders.push(init?.headers ?? {})
        return jsonResponse(200, {
          status: 'ok',
          message: 'Loaded',
          data: []
        })
      }
    })

    await Promise.all([client.request('/devices'), client.request('/auth/sessions')])

    expect(refreshCalls).toBe(1)
    expect(protectedHeaders).toHaveLength(2)
    expect(protectedHeaders[0]).toMatchObject({ Authorization: 'Bearer new-access' })
    expect(protectedHeaders[1]).toMatchObject({ Authorization: 'Bearer new-access' })
  })

  it('throws ApiRequestError for backend error envelopes', async () => {
    const client = new ApiClient({
      apiBase: 'http://api.test/api/v1',
      backendBase: 'http://api.test',
      fetcher: async () =>
        jsonResponse(400, {
          status: 'error',
          message: 'Validation failed',
          data: { field: 'username' }
        })
    })

    await expect(client.request('/auth/login', { method: 'POST', auth: false })).rejects.toMatchObject<
      Partial<ApiRequestError>
    >({
      statusCode: 400,
      message: 'Validation failed',
      payload: { field: 'username' }
    })
  })

  it('wraps fetch failures and reads ApiRequestError-like objects structurally', async () => {
    const client = new ApiClient({
      apiBase: 'https://diplom.example.com/api/v1',
      backendBase: 'https://diplom.example.com',
      fetcher: async () => {
        throw new TypeError('Failed to fetch')
      }
    })

    await expect(client.request('/auth/login', { method: 'POST', auth: false })).rejects.toMatchObject<
      Partial<ApiRequestError>
    >({
      name: 'ApiRequestError',
      statusCode: 0,
      message: 'Unable to reach API at https://diplom.example.com/api/v1/auth/login. Failed to fetch'
    })

    expect(
      getApiRequestErrorMessage(
        {
          name: 'ApiRequestError',
          statusCode: 401,
          message: 'Invalid username or password'
        },
        'fallback'
      )
    ).toBe('Invalid username or password')
  })
})

function jsonResponse<T>(status: number, envelope: ApiEnvelope<T>): Response {
  return new Response(JSON.stringify(envelope), {
    status,
    headers: {
      'Content-Type': 'application/json'
    }
  })
}
