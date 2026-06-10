<template>
  <main class="min-h-screen bg-ink px-4 py-8">
    <div class="absolute right-4 top-4">
      <ThemeSwitcher />
    </div>
    <div class="mx-auto flex min-h-[calc(100vh-4rem)] max-w-6xl items-center justify-center">
      <slot />
    </div>
  </main>
</template>
