import { applyTheme, loadStoredTheme } from '~/utils/theme'

// Apply the stored theme as early as possible on the client to avoid a flash of
// the default theme before the session (and the user's saved theme) load.
export default defineNuxtPlugin(() => {
  applyTheme(loadStoredTheme())
})
