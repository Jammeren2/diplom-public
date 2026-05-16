export default defineNuxtRouteMiddleware((to) => {
  if (process.server) {
    return
  }

  const auth = useAuth()
  auth.restoreSession()

  if (to.meta.public) {
    if (auth.isAuthenticated.value && to.path === '/login') {
      return navigateTo('/')
    }
    return
  }

  if (!auth.isAuthenticated.value) {
    return navigateTo('/login')
  }
})
