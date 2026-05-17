# Diplom Secure Dashboard

Nuxt + Tailwind frontend для операторского dashboard дипломного проекта.

## Stack

- Nuxt 4
- Vue 3
- Tailwind CSS через `@nuxtjs/tailwindcss`
- Vitest для unit tests

## Environment

По умолчанию frontend ожидает backend:

```env
NUXT_PUBLIC_BACKEND_BASE=https://diplom.example.com
NUXT_PUBLIC_API_BASE=https://diplom.example.com/api/v1
```

For local backend development, override these variables:

```env
NUXT_PUBLIC_BACKEND_BASE=http://127.0.0.1:8000
NUXT_PUBLIC_API_BASE=http://127.0.0.1:8000/api/v1
```

Swagger/OpenAPI доступен на `https://diplom.example.com/docs`, но frontend-запросы должны идти в
`https://diplom.example.com/api/v1`. Если в `NUXT_PUBLIC_API_BASE` случайно передать `/docs` или корень домена,
клиент нормализует адрес к `/api/v1`.

## Commands

```powershell
npm.cmd install
npm.cmd run dev
npm.cmd run build
npm.cmd run test
```

## API Coverage

Dashboard использует:

- `/auth/register`, `/auth/login`, `/auth/me`, `/auth/refresh`, `/auth/logout`
- `/auth/sessions`, `/auth/sessions/{session_uuid}`, `/auth/sessions/revoke-others`
- `/devices`, `/devices/claim`
- `/devices/{device_uuid}`, `/devices/{device_uuid}/config`
- `/devices/{device_uuid}/impacts`, `/devices/{device_uuid}/sensor-data`
- `/` и `/health`

Device-only endpoints намеренно не вызываются из UI.
