import type { Config } from 'tailwindcss'

export default {
  content: [
    './app.vue',
    './components/**/*.{vue,js,ts}',
    './composables/**/*.{js,ts}',
    './layouts/**/*.vue',
    './middleware/**/*.{js,ts}',
    './pages/**/*.vue',
    './utils/**/*.{js,ts}'
  ],
  theme: {
    extend: {
      colors: {
        ink: '#171b23',
        brand: '#00b856',
        accent: '#741982',
        panel: '#202632',
        muted: '#8d98a8'
      },
      boxShadow: {
        glow: '0 0 0 1px rgba(0, 184, 86, 0.2), 0 18px 60px rgba(0, 0, 0, 0.3)'
      }
    }
  },
  plugins: []
} satisfies Config
