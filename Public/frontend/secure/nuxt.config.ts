const backendBase = 'https://diplom.example.com/'
const apiBase = 'https://diplom.example.com/api/v1'

export default defineNuxtConfig({
  compatibilityDate: '2026-05-16',
  devtools: { enabled: false },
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
      apiBase,
      backendBase
    }
  },
  tailwindcss: {
    exposeConfig: false,
    viewer: false
  }
})
