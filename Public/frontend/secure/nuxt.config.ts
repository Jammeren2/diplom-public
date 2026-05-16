export default defineNuxtConfig({
  compatibilityDate: '2026-05-16',
  modules: ['@nuxtjs/tailwindcss'],
  css: ['~/assets/css/tailwind.css'],
  app: {
    head: {
      title: 'Diplom Secure Dashboard',
      htmlAttrs: {
        lang: 'ru'
      },
      meta: [
        { name: 'viewport', content: 'width=device-width, initial-scale=1' },
        {
          name: 'description',
          content: 'Операторский dashboard для мониторинга устройств дипломного проекта'
        }
      ]
    }
  },
  runtimeConfig: {
    public: {
      apiBase: process.env.NUXT_PUBLIC_API_BASE || 'https://diplom.example.com/api/v1',
      backendBase: process.env.NUXT_PUBLIC_BACKEND_BASE || 'https://diplom.example.com'
    }
  },
  tailwindcss: {
    exposeConfig: false,
    viewer: false
  }
})
