export type ThemeName = 'dark' | 'light' | 'sand' | 'indigo'

export interface ThemeMeta {
  key: ThemeName
  label: string
  bg: string
  surface: string
  brand: string
  text: string
}

export const THEMES: ThemeMeta[] = [
  { key: 'dark', label: 'Тёмная', bg: '#171b23', surface: '#202632', brand: '#00b856', text: '#f1f5f9' },
  { key: 'light', label: 'Светлая', bg: '#f4f6fa', surface: '#ffffff', brand: '#009646', text: '#0f172a' },
  { key: 'sand', label: 'Песочная', bg: '#ebe2d0', surface: '#f9f3e7', brand: '#ad6329', text: '#3b2f1e' },
  { key: 'indigo', label: 'Индиго', bg: '#0f172a', surface: '#1e293b', brand: '#6366f1', text: '#f8fafc' }
]

export const DEFAULT_THEME: ThemeName = 'dark'
const THEME_STORAGE_KEY = 'diplom_theme'

export function isTheme(value: unknown): value is ThemeName {
  return typeof value === 'string' && THEMES.some((theme) => theme.key === value)
}

export function applyTheme(theme: ThemeName): void {
  if (typeof document !== 'undefined') {
    document.documentElement.setAttribute('data-theme', theme)
  }
}

export function loadStoredTheme(): ThemeName {
  if (typeof window === 'undefined') {
    return DEFAULT_THEME
  }
  const stored = window.localStorage.getItem(THEME_STORAGE_KEY)
  return isTheme(stored) ? stored : DEFAULT_THEME
}

export function saveStoredTheme(theme: ThemeName): void {
  if (typeof window !== 'undefined') {
    window.localStorage.setItem(THEME_STORAGE_KEY, theme)
  }
}
