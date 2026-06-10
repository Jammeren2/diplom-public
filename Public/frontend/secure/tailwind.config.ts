import type { Config } from 'tailwindcss'

// Colours resolve through CSS variables (channel form "R G B") so a single
// [data-theme] swap on <html> re-skins the whole app. <alpha-value> keeps the
// /opacity utilities (bg-white/5, border-white/10, …) working.
const c = (name: string) => `rgb(var(${name}) / <alpha-value>)`

export default {
  content: [
    './app.vue',
    './components/**/*.{vue,js,ts}',
    './composables/**/*.{js,ts}',
    './layouts/**/*.vue',
    './middleware/**/*.{js,ts}',
    './pages/**/*.vue',
    './plugins/**/*.{js,ts}',
    './utils/**/*.{js,ts}'
  ],
  theme: {
    extend: {
      colors: {
        ink: c('--c-ink'),
        brand: c('--c-brand'),
        accent: c('--c-accent'),
        panel: c('--c-panel'),
        muted: c('--c-muted'),
        white: c('--c-white'),
        slate: {
          100: c('--c-slate-100'),
          200: c('--c-slate-200'),
          300: c('--c-slate-300'),
          400: c('--c-slate-400'),
          500: c('--c-slate-500')
        }
      },
      boxShadow: {
        glow: '0 0 0 1px rgb(var(--c-brand) / 0.2), 0 18px 60px rgba(0, 0, 0, 0.3)'
      }
    }
  },
  plugins: []
} satisfies Config
