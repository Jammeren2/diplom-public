<template>
  <div class="space-y-6">
    <div class="flex flex-col gap-4 xl:flex-row xl:items-end xl:justify-between">
      <div>
        <NuxtLink class="inline-flex items-center gap-2 text-sm text-slate-400 hover:text-white" to="/">
          <ArrowLeft class="h-4 w-4" />
          К dashboard
        </NuxtLink>
        <div class="mt-3 flex flex-wrap items-center gap-3">
          <h1 class="text-3xl font-semibold text-white">{{ detail?.name ?? 'Устройство' }}</h1>
          <StatusPill v-if="detail" :tone="online ? 'green' : 'slate'">
            {{ online ? 'онлайн' : 'нет свежей связи' }}
          </StatusPill>
          <StatusPill v-if="detail" :tone="isOwnDevice ? 'green' : 'purple'">
            {{ accessLabel }}
          </StatusPill>
        </div>
        <p class="mt-1 font-mono text-sm text-slate-400">{{ deviceUuid }}</p>
      </div>
      <div class="flex flex-wrap gap-3">
        <button class="btn-secondary" type="button" :disabled="historyLoading" @click="reloadHistory">
          <RefreshCw class="h-4 w-4" :class="{ 'animate-spin': historyLoading }" />
          Обновить историю
        </button>
        <button class="btn-primary" type="button" :disabled="loading" @click="loadAll">
          <RefreshCw class="h-4 w-4" :class="{ 'animate-spin': loading }" />
          Обновить всё
        </button>
      </div>
    </div>

    <div v-if="error" class="rounded-md border border-red-400/30 bg-red-500/10 px-4 py-3 text-sm text-red-100">
      {{ error }}
    </div>

    <section v-if="loading && !detail" class="panel p-6 text-sm text-slate-400">Загрузка устройства...</section>

    <template v-else-if="detail">
      <div class="grid gap-4 md:grid-cols-2 2xl:grid-cols-5">
        <MetricCard title="Тип" :value="detail.device_type" :hint="`владелец: ${ownerLabel}`">
          <template #icon><Cpu class="h-5 w-5" /></template>
        </MetricCard>
        <MetricCard title="Батарея" :value="formatNumber(detail.battery_level, ' V')" hint="Последнее значение">
          <template #icon><Battery class="h-5 w-5" /></template>
        </MetricCard>
        <MetricCard title="Связь" :value="lastSeenLabel" hint="last_seen">
          <template #icon><Wifi class="h-5 w-5" /></template>
        </MetricCard>
        <MetricCard :title="metricDataTitle" :value="metricDataValue" :hint="metricDataHint">
          <template #icon><Thermometer class="h-5 w-5" /></template>
        </MetricCard>
        <MetricCard v-if="!isMotionCamera && !isWaterLeakSensor && !isIRController" title="События" :value="impactHistory?.total_available ?? 0" hint="всего ударов">
          <template #icon><ShieldAlert class="h-5 w-5" /></template>
        </MetricCard>
        <MetricCard v-else-if="isWaterLeakSensor" :title="leakLastTempLabel" :value="leakLastTemp" hint="последнее значение из статуса">
          <template #icon><Thermometer class="h-5 w-5" /></template>
        </MetricCard>
        <MetricCard v-else-if="isIRController" title="Ожидают" :value="pendingIrCount" hint="команд в очереди">
          <template #icon><Zap class="h-5 w-5" /></template>
        </MetricCard>
        <MetricCard v-else-if="isMotionCamera" title="SD-карта" :value="photos.filter(p => p.stored_on_sd).length" hint="фото сохранено на SD">
          <template #icon><Camera class="h-5 w-5" /></template>
        </MetricCard>
      </div>

      <section class="panel p-5">
        <div class="flex flex-col gap-4 xl:flex-row xl:items-end xl:justify-between">
          <div>
            <p class="label">Доступ</p>
            <h2 class="mt-1 text-xl font-semibold text-white">Владелец: {{ ownerLabel }}</h2>
          </div>
          <form v-if="isOwnDevice" class="grid w-full gap-3 md:grid-cols-[minmax(220px,1fr)_auto_auto] xl:max-w-3xl" @submit.prevent="shareDevice">
            <label class="space-y-2">
              <span class="label">Логин пользователя</span>
              <input v-model.trim="shareUsername" class="field" placeholder="username" type="text" />
            </label>
            <button class="btn-primary self-end" type="submit" :disabled="shareLoading || !shareUsername">
              <Share2 class="h-4 w-4" />
              Поделиться
            </button>
            <button class="btn-danger self-end" type="button" :disabled="deletingDevice" @click="deleteCurrentDevice">
              <Trash2 class="h-4 w-4" />
              Удалить
            </button>
          </form>
          <StatusPill v-else tone="purple">{{ accessLabel }}</StatusPill>
        </div>
        <div v-if="accessMessage" class="mt-4 rounded-md border border-brand/30 bg-brand/10 px-4 py-3 text-sm text-brand">
          {{ accessMessage }}
        </div>
      </section>

      <!-- Time filter — only for devices with standard history -->
      <section v-if="hasSensorHistory || hasImpactHistory" class="panel p-4">
        <div class="flex flex-col gap-4 xl:flex-row xl:items-end xl:justify-between">
          <div>
            <p class="label">Период анализа</p>
            <div class="mt-2 flex flex-wrap gap-2">
              <button
                v-for="preset in timePresets"
                :key="preset.key"
                class="rounded-md border px-3 py-2 text-sm font-semibold transition"
                :class="timePreset === preset.key ? 'border-brand/40 bg-brand/15 text-brand' : 'border-white/10 text-slate-300 hover:bg-white/5'"
                type="button"
                @click="applyPreset(preset.key)"
              >
                {{ preset.label }}
              </button>
            </div>
          </div>

          <div class="grid gap-3 md:grid-cols-[1fr_1fr_auto]">
            <label class="space-y-2">
              <span class="label">Начало</span>
              <input v-model="startInput" class="field" type="datetime-local" @change="timePreset = 'custom'" />
            </label>
            <label class="space-y-2">
              <span class="label">Конец</span>
              <input v-model="endInput" class="field" type="datetime-local" @change="timePreset = 'custom'" />
            </label>
            <button class="btn-primary self-end" type="button" :disabled="historyLoading" @click="applyHistoryFilters">
              <Filter class="h-4 w-4" />
              Применить
            </button>
          </div>
        </div>
      </section>

      <div class="flex flex-wrap gap-2 border-b border-white/10">
        <button
          v-for="tab in tabs"
          :key="tab.key"
          class="-mb-px rounded-t-md border border-transparent px-4 py-2 text-sm font-semibold transition"
          :class="activeTab === tab.key ? 'border-white/10 border-b-ink bg-ink text-brand' : 'text-slate-400 hover:text-white'"
          type="button"
          @click="activeTab = tab.key"
        >
          {{ tab.label }}
        </button>
      </div>

      <!-- ── OVERVIEW ──────────────────────────────────────────────────── -->
      <section v-if="activeTab === 'overview'" class="space-y-6">
        <div v-if="hasSensorHistory || hasImpactHistory" class="grid gap-6 2xl:grid-cols-[1.2fr_0.8fr]">
          <TelemetryHistoryChart
            v-if="hasSensorHistory"
            title="Телеметрия"
            headline="Ключевые датчики"
            :subtitle="historySubtitle"
            :series="overviewSensorSeries"
          />
          <TelemetryHistoryChart
            v-if="hasImpactHistory"
            title="События"
            headline="Удары по времени"
            :subtitle="historySubtitle"
            :series="impactChartSeries"
          />
        </div>

        <!-- MotionCamera overview -->
        <template v-if="isMotionCamera">
          <section class="panel p-5">
            <div class="mb-4">
              <p class="label">Состояние камеры</p>
              <h2 class="mt-1 text-xl font-semibold text-white">Последний статус</h2>
            </div>
            <dl class="grid gap-3 md:grid-cols-3 text-sm">
              <div class="rounded-md border border-white/10 bg-white/[0.02] p-3">
                <dt class="text-slate-400">Расстояние</dt>
                <dd class="mt-1 text-lg font-semibold text-white">{{ formatNumber(detail.last_status_payload?.data?.distance_cm, ' см') }}</dd>
              </div>
              <div class="rounded-md border border-white/10 bg-white/[0.02] p-3">
                <dt class="text-slate-400">Базовая линия</dt>
                <dd class="mt-1 text-lg font-semibold text-white">{{ formatNumber(detail.last_status_payload?.data?.baseline_cm, ' см') }}</dd>
              </div>
              <div class="rounded-md border border-white/10 bg-white/[0.02] p-3">
                <dt class="text-slate-400">RSSI</dt>
                <dd class="mt-1 text-lg font-semibold text-white">{{ formatNumber(detail.last_status_payload?.data?.rssi, ' dBm') }}</dd>
              </div>
            </dl>
          </section>
          <section class="panel overflow-hidden">
            <div class="border-b border-white/10 p-4">
              <p class="label">Последние фото</p>
              <h2 class="mt-1 text-xl font-semibold text-white">Лента захватов</h2>
            </div>
            <div v-if="!photos.length" class="p-6 text-sm text-slate-400">Фото пока нет.</div>
            <div v-else class="grid gap-3 p-4 sm:grid-cols-2 xl:grid-cols-3">
              <PhotoCard
                v-for="photo in photos.slice(0, 6)"
                :key="photo.id"
                :photo="photo"
                :loading="photoViewLoading === photo.id"
                @view="viewPhoto(photo)"
              />
            </div>
          </section>
        </template>

        <!-- WaterLeakSensor overview -->
        <template v-if="isWaterLeakSensor">
          <section class="panel p-5">
            <div class="mb-4">
              <p class="label">Текущий статус датчика</p>
              <h2 class="mt-1 text-xl font-semibold text-white">Последнее измерение</h2>
            </div>
            <dl class="grid gap-3 md:grid-cols-4 text-sm">
              <div class="rounded-md border border-white/10 bg-white/[0.02] p-3">
                <dt class="text-slate-400">Температура</dt>
                <dd class="mt-1 text-lg font-semibold text-white">{{ formatNumber(detail.last_status_payload?.data?.temperature, ' °C') }}</dd>
              </div>
              <div class="rounded-md border border-white/10 bg-white/[0.02] p-3">
                <dt class="text-slate-400">Влажность</dt>
                <dd class="mt-1 text-lg font-semibold text-white">{{ formatNumber(detail.last_status_payload?.data?.humidity, '%') }}</dd>
              </div>
              <div class="rounded-md border border-white/10 bg-white/[0.02] p-3">
                <dt class="text-slate-400">Давление</dt>
                <dd class="mt-1 text-lg font-semibold text-white">{{ formatNumber(detail.last_status_payload?.data?.pressure, '') }}</dd>
              </div>
              <div class="rounded-md border border-white/10 bg-white/[0.02] p-3">
                <dt class="text-slate-400">ADC (HW-038)</dt>
                <dd class="mt-1 text-lg font-semibold text-white">{{ detail.last_status_payload?.data?.adc_value ?? 'нет данных' }}</dd>
              </div>
            </dl>
          </section>
        </template>

        <!-- IRController overview -->
        <template v-if="isIRController">
          <section class="panel p-5">
            <div class="mb-4">
              <p class="label">Быстрое управление</p>
              <h2 class="mt-1 text-xl font-semibold text-white">ИК контроллер Electra</h2>
            </div>
            <IrControlPanel
              v-if="isOwnDevice"
              :loading="irSendLoading"
              :default-temp="Number(detail.configuration?.default_temp ?? 22)"
              @send="sendIrCommand"
            />
            <div v-else class="rounded-md border border-white/10 bg-white/[0.03] px-4 py-3 text-sm text-slate-300">
              Управление доступно владельцу устройства.
            </div>
          </section>
        </template>

        <!-- Recent events feed (all types) -->
        <section class="panel overflow-hidden">
          <div class="border-b border-white/10 p-4">
            <p class="label">Лента оператора</p>
            <h2 class="mt-1 text-xl font-semibold text-white">Последние события</h2>
          </div>
          <div v-if="!recentTimeline.length" class="p-6 text-sm text-slate-400">За выбранный период событий нет.</div>
          <div v-else class="divide-y divide-white/5">
            <div
              v-for="event in recentTimeline"
              :key="event.key"
              class="grid gap-2 px-4 py-3 md:grid-cols-[180px_1fr_180px]"
            >
              <div class="text-sm text-slate-400">{{ formatDate(event.timestamp) }}</div>
              <div>
                <div class="font-semibold text-white">{{ event.title }}</div>
                <div class="text-sm text-slate-400">{{ event.detail }}</div>
              </div>
              <div class="text-sm font-semibold text-slate-200 md:text-right">{{ event.value }}</div>
            </div>
          </div>
        </section>
      </section>

      <!-- ── TELEMETRY ─────────────────────────────────────────────────── -->
      <section v-else-if="activeTab === 'telemetry'" class="space-y-6">
        <section class="panel p-4">
          <div class="flex flex-col gap-4 xl:flex-row xl:items-center xl:justify-between">
            <div>
              <p class="label">Датчики</p>
              <h2 class="mt-1 text-xl font-semibold text-white">Графики и фильтры телеметрии</h2>
            </div>
            <div class="flex flex-wrap gap-2">
              <button
                v-for="metric in sensorMetricConfigs"
                :key="metric.key"
                class="rounded-md border px-3 py-2 text-sm font-semibold transition"
                :class="selectedSensorMetrics[metric.key] ? 'border-brand/40 bg-brand/15 text-brand' : 'border-white/10 text-slate-300 hover:bg-white/5'"
                type="button"
                @click="selectedSensorMetrics[metric.key] = !selectedSensorMetrics[metric.key]"
              >
                {{ metric.label }}
              </button>
            </div>
          </div>

          <div class="mt-4 flex flex-wrap items-center gap-2">
            <button class="btn-secondary px-3 py-1.5 text-xs" type="button" @click="showSensorFilters = !showSensorFilters">
              <SlidersHorizontal class="h-3.5 w-3.5" />
              Фильтры
            </button>
            <span
              v-for="badge in sensorFilterBadges"
              :key="badge"
              class="rounded-md border border-white/10 bg-white/[0.04] px-2 py-1 text-xs text-slate-300"
            >
              {{ badge }}
            </span>
          </div>

          <form v-if="showSensorFilters" class="mt-4 grid gap-3 md:grid-cols-2 xl:grid-cols-4" @submit.prevent="applyHistoryFilters">
            <label v-for="filter in sensorFilterFields" :key="filter.key" class="space-y-2">
              <span class="label">{{ filter.label }}</span>
              <input v-model="sensorFilters[filter.key]" class="field" type="number" :step="filter.step" />
            </label>
            <div class="flex items-end gap-2 xl:col-span-4">
              <button class="btn-primary" type="submit" :disabled="historyLoading">Применить фильтры</button>
              <button class="btn-secondary" type="button" :disabled="historyLoading" @click="clearSensorFilters">Очистить</button>
            </div>
          </form>
        </section>

        <TelemetryHistoryChart
          title="Телеметрия"
          headline="Данные датчиков"
          :subtitle="historySubtitle"
          :series="sensorChartSeries"
        />

        <HistoryTableShell
          title="Таблица датчиков"
          :total="sensorHistory?.total ?? 0"
          :limit="historyLimit"
          :offset="sensorOffset"
          :has-more="sensorHistory?.has_more ?? false"
          @next="nextSensorPage"
          @prev="prevSensorPage"
        >
          <table class="min-w-full">
            <thead class="table-head sticky top-0">
              <tr>
                <th class="px-4 py-3">Время</th>
                <th class="px-4 py-3">Temp</th>
                <th class="px-4 py-3">Humidity</th>
                <th class="px-4 py-3">Pressure</th>
                <th class="px-4 py-3">CO2</th>
                <th class="px-4 py-3">Vbat</th>
                <th class="px-4 py-3">RSSI</th>
              </tr>
            </thead>
            <tbody>
              <tr v-for="row in sensors" :key="row.id" class="hover:bg-white/[0.03]">
                <td class="table-cell text-slate-300">{{ formatDate(row.timestamp) }}</td>
                <td class="table-cell text-slate-300">{{ formatNumber(row.temperature, ' °C') }}</td>
                <td class="table-cell text-slate-300">{{ formatNumber(row.humidity, '%') }}</td>
                <td class="table-cell text-slate-300">{{ formatNumber(row.pressure, ' hPa') }}</td>
                <td class="table-cell text-slate-300">{{ formatNumber(row.co2_ppm, ' ppm') }}</td>
                <td class="table-cell text-slate-300">{{ formatNumber(row.vbat, ' V') }}</td>
                <td class="table-cell text-slate-300">{{ formatNumber(row.rssi, ' dBm') }}</td>
              </tr>
            </tbody>
          </table>
          <template #empty>Нет данных по выбранному фильтру.</template>
        </HistoryTableShell>
      </section>

      <!-- ── EVENTS (impacts) ──────────────────────────────────────────── -->
      <section v-else-if="activeTab === 'events'" class="space-y-6">
        <section class="panel p-4">
          <div class="flex flex-col gap-4 xl:flex-row xl:items-center xl:justify-between">
            <div>
              <p class="label">Удары</p>
              <h2 class="mt-1 text-xl font-semibold text-white">События и тревоги</h2>
            </div>
            <div class="flex flex-wrap gap-2">
              <button
                v-for="severity in severityOptions"
                :key="severity.value"
                class="rounded-md border px-3 py-2 text-sm font-semibold transition"
                :class="impactFilters.severity === severity.value ? 'border-brand/40 bg-brand/15 text-brand' : 'border-white/10 text-slate-300 hover:bg-white/5'"
                type="button"
                @click="impactFilters.severity = impactFilters.severity === severity.value ? '' : severity.value"
              >
                {{ severity.label }}
              </button>
              <label class="inline-flex items-center gap-2 rounded-md border border-white/10 px-3 py-2 text-sm text-slate-300">
                <input v-model="showImpactVbat" class="h-4 w-4 rounded border-white/20 bg-ink text-brand" type="checkbox" />
                Vbat
              </label>
            </div>
          </div>

          <div class="mt-4 flex flex-wrap items-center gap-2">
            <button class="btn-secondary px-3 py-1.5 text-xs" type="button" @click="showImpactFilters = !showImpactFilters">
              <SlidersHorizontal class="h-3.5 w-3.5" />
              Фильтры
            </button>
            <span
              v-for="badge in impactFilterBadges"
              :key="badge"
              class="rounded-md border border-white/10 bg-white/[0.04] px-2 py-1 text-xs text-slate-300"
            >
              {{ badge }}
            </span>
          </div>

          <form v-if="showImpactFilters" class="mt-4 grid gap-3 md:grid-cols-2 xl:grid-cols-4" @submit.prevent="applyHistoryFilters">
            <label v-for="filter in impactFilterFields" :key="filter.key" class="space-y-2">
              <span class="label">{{ filter.label }}</span>
              <input v-model="impactFilters[filter.key]" class="field" type="number" :step="filter.step" />
            </label>
            <div class="flex items-end gap-2 xl:col-span-4">
              <button class="btn-primary" type="submit" :disabled="historyLoading">Применить фильтры</button>
              <button class="btn-secondary" type="button" :disabled="historyLoading" @click="clearImpactFilters">Очистить</button>
            </div>
          </form>
        </section>

        <TelemetryHistoryChart
          title="События"
          headline="Удары и питание"
          :subtitle="historySubtitle"
          :series="impactChartSeries"
        />

        <HistoryTableShell
          title="Таблица ударов"
          :total="impactHistory?.total ?? 0"
          :limit="historyLimit"
          :offset="impactOffset"
          :has-more="impactHistory?.has_more ?? false"
          @next="nextImpactPage"
          @prev="prevImpactPage"
        >
          <table class="min-w-full">
            <thead class="table-head sticky top-0">
              <tr>
                <th class="px-4 py-3">Время</th>
                <th class="px-4 py-3">Уровень</th>
                <th class="px-4 py-3">Ускорение</th>
                <th class="px-4 py-3">Vbat</th>
              </tr>
            </thead>
            <tbody>
              <tr v-for="event in impacts" :key="event.id" class="hover:bg-white/[0.03]">
                <td class="table-cell text-slate-300">{{ formatDate(event.timestamp) }}</td>
                <td class="table-cell">
                  <StatusPill :tone="event.severity === 'strong' ? 'red' : 'yellow'">{{ event.severity }}</StatusPill>
                </td>
                <td class="table-cell text-slate-300">{{ formatNumber(event.acceleration, ' g') }}</td>
                <td class="table-cell text-slate-300">{{ formatNumber(event.vbat, ' V') }}</td>
              </tr>
            </tbody>
          </table>
          <template #empty>Нет ударов по выбранному фильтру.</template>
        </HistoryTableShell>
      </section>

      <!-- ── PHOTOS (MotionCamera) ─────────────────────────────────────── -->
      <section v-else-if="activeTab === 'photos'" class="space-y-6">
        <section class="panel p-4">
          <div class="flex flex-col gap-4 xl:flex-row xl:items-center xl:justify-between">
            <div>
              <p class="label">MotionCamera</p>
              <h2 class="mt-1 text-xl font-semibold text-white">Захваченные фото</h2>
            </div>
            <button class="btn-secondary" type="button" :disabled="historyLoading" @click="loadPhotos">
              <RefreshCw class="h-4 w-4" :class="{ 'animate-spin': historyLoading }" />
              Обновить
            </button>
          </div>
        </section>

        <div v-if="historyLoading && !photos.length" class="panel p-6 text-sm text-slate-400">Загрузка фото...</div>
        <div v-else-if="!photos.length" class="panel p-6 text-sm text-slate-400">Фото пока не было загружено устройством.</div>
        <div v-else class="grid gap-4 sm:grid-cols-2 xl:grid-cols-3 2xl:grid-cols-4">
          <PhotoCard
            v-for="photo in photos"
            :key="photo.id"
            :photo="photo"
            :loading="photoViewLoading === photo.id"
            @view="viewPhoto(photo)"
          />
        </div>
      </section>

      <!-- ── LEAKS (WaterLeakSensor) ───────────────────────────────────── -->
      <section v-else-if="activeTab === 'leaks'" class="space-y-6">
        <section class="panel p-4">
          <div class="flex flex-col gap-4 xl:flex-row xl:items-center xl:justify-between">
            <div>
              <p class="label">WaterLeakSensor</p>
              <h2 class="mt-1 text-xl font-semibold text-white">Тревоги протечки и температуры</h2>
            </div>
            <button class="btn-secondary" type="button" :disabled="historyLoading" @click="loadLeakEvents">
              <RefreshCw class="h-4 w-4" :class="{ 'animate-spin': historyLoading }" />
              Обновить
            </button>
          </div>
        </section>

        <section class="panel overflow-hidden">
          <div class="border-b border-white/10 p-4">
            <h2 class="text-lg font-semibold text-white">Журнал тревог</h2>
            <p class="mt-1 text-sm text-slate-400">{{ leakEvents.length }} записей загружено</p>
          </div>
          <div v-if="!leakEvents.length" class="p-6 text-sm text-slate-400">Тревог пока не зафиксировано.</div>
          <div v-else class="overflow-x-auto">
            <table class="min-w-full">
              <thead class="table-head sticky top-0">
                <tr>
                  <th class="px-4 py-3">Время</th>
                  <th class="px-4 py-3">Тип тревоги</th>
                  <th class="px-4 py-3">Температура</th>
                  <th class="px-4 py-3">Влажность</th>
                  <th class="px-4 py-3">Давление</th>
                  <th class="px-4 py-3">ADC</th>
                </tr>
              </thead>
              <tbody>
                <tr v-for="event in leakEvents" :key="event.id" class="hover:bg-white/[0.03]">
                  <td class="table-cell text-slate-300">{{ formatDate(event.timestamp) }}</td>
                  <td class="table-cell">
                    <StatusPill :tone="leakEventTone(event.event_type)">{{ leakEventLabel(event.event_type) }}</StatusPill>
                  </td>
                  <td class="table-cell text-slate-300">{{ formatNumber(event.temperature, ' °C') }}</td>
                  <td class="table-cell text-slate-300">{{ formatNumber(event.humidity, '%') }}</td>
                  <td class="table-cell text-slate-300">{{ formatNumber(event.pressure, '') }}</td>
                  <td class="table-cell text-slate-300">{{ event.adc_value ?? '—' }}</td>
                </tr>
              </tbody>
            </table>
          </div>
        </section>
      </section>

      <!-- ── IR COMMANDS (IRController) ───────────────────────────────── -->
      <section v-else-if="activeTab === 'ir_commands'" class="space-y-6">
        <section class="panel p-5">
          <div class="mb-5">
            <p class="label">ИК контроллер Electra</p>
            <h2 class="mt-1 text-xl font-semibold text-white">Управление кондиционером</h2>
          </div>
          <IrControlPanel
            v-if="isOwnDevice"
            :loading="irSendLoading"
            :default-temp="Number(detail.configuration?.default_temp ?? 22)"
            @send="sendIrCommand"
          />
          <div v-else class="rounded-md border border-white/10 bg-white/[0.03] px-4 py-3 text-sm text-slate-300">
            Управление доступно владельцу устройства.
          </div>
        </section>

        <section class="panel overflow-hidden">
          <div class="flex items-center justify-between border-b border-white/10 p-4">
            <div>
              <p class="label">История команд</p>
              <h2 class="mt-1 text-lg font-semibold text-white">Последние {{ irCommands.length }} команд</h2>
            </div>
            <button class="btn-secondary px-3 py-1.5 text-xs" type="button" :disabled="historyLoading" @click="loadIrCommands">
              <RefreshCw class="h-3.5 w-3.5" :class="{ 'animate-spin': historyLoading }" />
              Обновить
            </button>
          </div>
          <div v-if="!irCommands.length" class="p-6 text-sm text-slate-400">Команды пока не отправлялись.</div>
          <div v-else class="overflow-x-auto">
            <table class="min-w-full">
              <thead class="table-head sticky top-0">
                <tr>
                  <th class="px-4 py-3">Время</th>
                  <th class="px-4 py-3">Команда</th>
                  <th class="px-4 py-3">Температура</th>
                  <th class="px-4 py-3">Статус</th>
                  <th class="px-4 py-3">Доставлено</th>
                </tr>
              </thead>
              <tbody>
                <tr v-for="cmd in irCommands" :key="cmd.id" class="hover:bg-white/[0.03]">
                  <td class="table-cell text-slate-300">{{ formatDate(cmd.created_at) }}</td>
                  <td class="table-cell font-semibold text-white">{{ irCommandLabel(cmd.command) }}</td>
                  <td class="table-cell text-slate-300">{{ cmd.temperature !== null ? `${cmd.temperature} °C` : '—' }}</td>
                  <td class="table-cell">
                    <StatusPill :tone="irCommandStatusTone(cmd.status)">{{ irCommandStatusLabel(cmd.status) }}</StatusPill>
                  </td>
                  <td class="table-cell text-slate-300">{{ formatDate(cmd.delivered_at) }}</td>
                </tr>
              </tbody>
            </table>
          </div>
        </section>
      </section>

      <!-- ── CONFIG ────────────────────────────────────────────────────── -->
      <section v-else-if="activeTab === 'config'" class="grid gap-6 xl:grid-cols-[1fr_420px]">
        <section class="panel p-5">
          <div class="mb-5">
            <p class="label">Управление</p>
            <h2 class="mt-1 text-xl font-semibold text-white">Конфигурация устройства</h2>
          </div>
          <DeviceConfigForm
            v-if="isOwnDevice"
            :configuration="config?.configuration ?? detail.configuration"
            :device-type="detail.device_type"
            :loading="savingConfig"
            @save="saveConfig"
          />
          <div v-else class="rounded-md border border-white/10 bg-white/[0.03] px-4 py-3 text-sm text-slate-300">
            Конфигурацию может менять только владелец устройства.
          </div>
        </section>

        <section class="panel overflow-hidden">
          <div class="border-b border-white/10 p-4">
            <h2 class="text-lg font-semibold text-white">Текущие значения</h2>
          </div>
          <PayloadBlock :value="config ?? detail.configuration" />
        </section>
      </section>

      <!-- ── DIAGNOSTICS ────────────────────────────────────────────────── -->
      <section v-else-if="activeTab === 'diagnostics'" class="grid gap-6 xl:grid-cols-2">
        <section class="panel overflow-hidden">
          <div class="border-b border-white/10 p-4">
            <p class="label">Диагностика</p>
            <h2 class="mt-1 text-xl font-semibold text-white">Профиль устройства</h2>
          </div>
          <dl class="grid gap-3 p-4 text-sm">
            <div class="flex justify-between gap-4">
              <dt class="text-slate-400">Hardware hash</dt>
              <dd class="break-all font-mono text-slate-200">{{ detail.hardware_hash }}</dd>
            </div>
            <div class="flex justify-between gap-4">
              <dt class="text-slate-400">Создано</dt>
              <dd class="text-slate-200">{{ formatDate(detail.created_at) }}</dd>
            </div>
            <div class="flex justify-between gap-4">
              <dt class="text-slate-400">Владелец</dt>
              <dd class="text-slate-200">{{ ownerLabel }}</dd>
            </div>
            <div class="flex justify-between gap-4">
              <dt class="text-slate-400">Последняя связь</dt>
              <dd class="text-slate-200">{{ formatDate(detail.last_seen) }}</dd>
            </div>
            <div class="flex justify-between gap-4">
              <dt class="text-slate-400">Авторизовано</dt>
              <dd>
                <StatusPill :tone="detail.is_authorized ? 'green' : 'yellow'">
                  {{ detail.is_authorized ? 'да' : 'ожидает' }}
                </StatusPill>
              </dd>
            </div>
          </dl>
        </section>
        <section class="panel overflow-hidden">
          <div class="border-b border-white/10 p-4">
            <h2 class="text-lg font-semibold text-white">Последний status payload</h2>
          </div>
          <PayloadBlock :value="detail.last_status_payload" />
        </section>
        <section class="panel overflow-hidden">
          <div class="border-b border-white/10 p-4">
            <h2 class="text-lg font-semibold text-white">Registration payload</h2>
          </div>
          <PayloadBlock :value="detail.registration_payload" />
        </section>
        <section class="panel overflow-hidden">
          <div class="border-b border-white/10 p-4">
            <h2 class="text-lg font-semibold text-white">Device detail</h2>
          </div>
          <PayloadBlock :value="detail" />
        </section>
      </section>
    </template>
  </div>
</template>

<script setup lang="ts">
import {
  ArrowLeft,
  Battery,
  Camera,
  Cpu,
  Filter,
  RefreshCw,
  Share2,
  ShieldAlert,
  SlidersHorizontal,
  Thermometer,
  Trash2,
  Wifi,
  Zap
} from 'lucide-vue-next'
import type {
  DeviceConfigResponse,
  DeviceDetail,
  DeviceShareResponse,
  ImpactEventRead,
  ImpactHistoryResponse,
  IRCommandRead,
  JsonObject,
  LeakEventRead,
  MotionPhotoRead,
  SensorDataRead,
  SensorHistoryResponse
} from '~/types/api'
import { getApiRequestErrorMessage } from '~/utils/apiClient'
import {
  buildDeviceTabs,
  buildHistoryQuery,
  resolvePresetRange,
  toApiDateTime,
  type DeviceTabKey,
  type TimePreset
} from '~/utils/historyFilters'
import { formatDate, formatNumber, isRecentlySeen } from '~/utils/format'

type SensorMetricKey = 'temperature' | 'humidity' | 'pressure' | 'co2_ppm' | 'vbat' | 'rssi'
type SensorFilterKey =
  | 'min_temperature'
  | 'max_temperature'
  | 'min_humidity'
  | 'max_humidity'
  | 'min_pressure'
  | 'max_pressure'
  | 'min_co2_ppm'
  | 'max_co2_ppm'
  | 'min_vbat'
  | 'max_vbat'
  | 'min_rssi'
  | 'max_rssi'
type ImpactFilterKey = 'severity' | 'min_acceleration' | 'max_acceleration' | 'min_vbat' | 'max_vbat'

interface ChartPoint {
  timestamp: string
  value: number
  severity?: string | null
}

interface ChartSeries {
  name: string
  unit?: string
  type?: 'line' | 'bar' | 'scatter'
  color?: string
  smooth?: boolean
  points: ChartPoint[]
}

const route = useRoute()
const api = useApiClient()
const deviceUuid = computed(() => String(route.params.uuid))
const defaultRange = resolvePresetRange('24h')
const DEVICE_POLL_MS = 10_000

const detail = ref<DeviceDetail | null>(null)
const config = ref<DeviceConfigResponse | null>(null)
const impactHistory = ref<ImpactHistoryResponse | null>(null)
const sensorHistory = ref<SensorHistoryResponse | null>(null)
const photos = ref<MotionPhotoRead[]>([])
const leakEvents = ref<LeakEventRead[]>([])
const irCommands = ref<IRCommandRead[]>([])

const activeTab = ref<DeviceTabKey>('overview')
const loading = ref(false)
const historyLoading = ref(false)
const savingConfig = ref(false)
const irSendLoading = ref(false)
const photoViewLoading = ref<number | null>(null)
const shareLoading = ref(false)
const deletingDevice = ref(false)
const error = ref('')
const accessMessage = ref('')
const shareUsername = ref('')
const historyLimit = ref(1000)
const impactOffset = ref(0)
const sensorOffset = ref(0)
const timePreset = ref<TimePreset>('24h')
const startInput = ref(defaultRange.startAt ?? '')
const endInput = ref(defaultRange.endAt ?? '')
const showSensorFilters = ref(false)
const showImpactFilters = ref(false)
const showImpactVbat = ref(true)

const sensorFilters = reactive<Record<SensorFilterKey, string>>({
  min_temperature: '',
  max_temperature: '',
  min_humidity: '',
  max_humidity: '',
  min_pressure: '',
  max_pressure: '',
  min_co2_ppm: '',
  max_co2_ppm: '',
  min_vbat: '',
  max_vbat: '',
  min_rssi: '',
  max_rssi: ''
})

const impactFilters = reactive<Record<ImpactFilterKey, string>>({
  severity: '',
  min_acceleration: '',
  max_acceleration: '',
  min_vbat: '',
  max_vbat: ''
})

const selectedSensorMetrics = reactive<Record<SensorMetricKey, boolean>>({
  temperature: true,
  humidity: true,
  pressure: false,
  co2_ppm: true,
  vbat: false,
  rssi: false
})

const timePresets: Array<{ key: TimePreset; label: string }> = [
  { key: '15m', label: '15м' },
  { key: '1h', label: '1ч' },
  { key: '6h', label: '6ч' },
  { key: '24h', label: '24ч' },
  { key: '7d', label: '7д' },
  { key: 'custom', label: 'Custom' }
]

const sensorMetricConfigs: Array<{
  key: SensorMetricKey
  label: string
  unit: string
  color: string
  getValue: (row: SensorDataRead) => string | number | null | undefined
}> = [
  { key: 'temperature', label: 'Температура', unit: ' °C', color: '#f87171', getValue: (row) => row.temperature },
  { key: 'humidity', label: 'Влажность', unit: '%', color: '#38bdf8', getValue: (row) => row.humidity },
  { key: 'pressure', label: 'Давление', unit: ' hPa', color: '#34d399', getValue: (row) => row.pressure },
  { key: 'co2_ppm', label: 'CO2', unit: ' ppm', color: '#00b856', getValue: (row) => row.co2_ppm },
  { key: 'vbat', label: 'Батарея', unit: ' V', color: '#fbbf24', getValue: (row) => row.vbat },
  { key: 'rssi', label: 'RSSI', unit: ' dBm', color: '#a78bfa', getValue: (row) => row.rssi }
]

const sensorFilterFields: Array<{ key: SensorFilterKey; label: string; step: string }> = [
  { key: 'min_temperature', label: 'Температура min', step: '0.1' },
  { key: 'max_temperature', label: 'Температура max', step: '0.1' },
  { key: 'min_humidity', label: 'Влажность min', step: '0.1' },
  { key: 'max_humidity', label: 'Влажность max', step: '0.1' },
  { key: 'min_pressure', label: 'Давление min', step: '0.1' },
  { key: 'max_pressure', label: 'Давление max', step: '0.1' },
  { key: 'min_co2_ppm', label: 'CO2 min', step: '1' },
  { key: 'max_co2_ppm', label: 'CO2 max', step: '1' },
  { key: 'min_vbat', label: 'Vbat min', step: '0.01' },
  { key: 'max_vbat', label: 'Vbat max', step: '0.01' },
  { key: 'min_rssi', label: 'RSSI min', step: '1' },
  { key: 'max_rssi', label: 'RSSI max', step: '1' }
]

const impactFilterFields: Array<{ key: Exclude<ImpactFilterKey, 'severity'>; label: string; step: string }> = [
  { key: 'min_acceleration', label: 'Ускорение min', step: '0.1' },
  { key: 'max_acceleration', label: 'Ускорение max', step: '0.1' },
  { key: 'min_vbat', label: 'Vbat min', step: '0.01' },
  { key: 'max_vbat', label: 'Vbat max', step: '0.01' }
]

const severityOptions = [
  { value: 'light', label: 'Легкие' },
  { value: 'strong', label: 'Сильные' }
]

// ── Device type ─────────────────────────────────────────────────────────────
const deviceType = computed(() => detail.value?.device_type ?? '')
const isMotionCamera = computed(() => deviceType.value === 'MotionCamera')
const isWaterLeakSensor = computed(() => deviceType.value === 'WaterLeakSensor')
const isIRController = computed(() => deviceType.value === 'IRController')

// ── Derived state ────────────────────────────────────────────────────────────
const impacts = computed(() => impactHistory.value?.items ?? [])
const sensors = computed(() => sensorHistory.value?.items ?? [])
const hasImpactHistory = computed(() => (impactHistory.value?.total_available ?? detail.value?.recent_impacts.length ?? 0) > 0)
const hasSensorHistory = computed(() => (sensorHistory.value?.total_available ?? detail.value?.recent_sensor_data.length ?? 0) > 0)
const tabs = computed(() => buildDeviceTabs({
  hasSensorHistory: hasSensorHistory.value,
  hasImpactHistory: hasImpactHistory.value,
  deviceType: deviceType.value
}))
const online = computed(() => isRecentlySeen(detail.value?.last_seen))
const lastSeenLabel = computed(() => formatDate(detail.value?.last_seen))
const isOwnDevice = computed(() => detail.value?.access_level === 'owner')
const ownerLabel = computed(() => detail.value?.owner_username ?? 'не указан')
const accessLabel = computed(() => (isOwnDevice.value ? 'ваше устройство' : `доступ от ${ownerLabel.value}`))

const pendingIrCount = computed(() => irCommands.value.filter((cmd) => cmd.status === 'pending').length)

const metricDataTitle = computed(() => {
  if (isMotionCamera.value) return 'Фото'
  if (isWaterLeakSensor.value) return 'Утечки'
  if (isIRController.value) return 'ИК команды'
  return 'Телеметрия'
})
const metricDataValue = computed(() => {
  if (isMotionCamera.value) return photos.value.length
  if (isWaterLeakSensor.value) return leakEvents.value.length
  if (isIRController.value) return irCommands.value.length
  return sensorHistory.value?.total_available ?? 0
})
const metricDataHint = computed(() => {
  if (isMotionCamera.value) return 'загружено фото'
  if (isWaterLeakSensor.value) return 'событий тревоги загружено'
  if (isIRController.value) return 'команд загружено'
  return 'всего записей датчиков'
})

const leakLastTemp = computed(() => {
  const val = detail.value?.last_status_payload?.data?.temperature
  return formatNumber(val as string | number | null | undefined, ' °C')
})
const leakLastTempLabel = computed(() => 'Температура')

const historySubtitle = computed(() => {
  const from = toApiDateTime(startInput.value)
  const to = toApiDateTime(endInput.value)
  if (!from || !to) return 'все доступные данные'
  return `${formatDate(from)} - ${formatDate(to)}`
})

const sensorChartSeries = computed<ChartSeries[]>(() =>
  sensorMetricConfigs
    .filter((metric) => selectedSensorMetrics[metric.key])
    .map((metric) => ({
      name: metric.label,
      unit: metric.unit,
      type: 'line',
      color: metric.color,
      points: buildPoints(sensors.value, (row) => row.timestamp, metric.getValue)
    }))
    .filter((series) => series.points.length > 0)
)

const overviewSensorSeries = computed<ChartSeries[]>(() => {
  const keys: SensorMetricKey[] = ['co2_ppm', 'temperature', 'humidity']
  return sensorMetricConfigs
    .filter((metric) => keys.includes(metric.key))
    .map((metric) => ({
      name: metric.label,
      unit: metric.unit,
      type: 'line',
      color: metric.color,
      points: buildPoints(sensors.value, (row) => row.timestamp, metric.getValue)
    }))
    .filter((series) => series.points.length > 0)
})

const impactChartSeries = computed<ChartSeries[]>(() => {
  const lightPoints = buildPoints(
    impacts.value.filter((event) => event.severity === 'light'),
    (event) => event.timestamp,
    (event) => event.acceleration,
    (event) => event.severity
  )
  const strongPoints = buildPoints(
    impacts.value.filter((event) => event.severity === 'strong'),
    (event) => event.timestamp,
    (event) => event.acceleration,
    (event) => event.severity
  )
  const series: ChartSeries[] = [
    { name: 'Легкие удары', unit: ' g', type: 'scatter', color: '#fbbf24', points: lightPoints },
    { name: 'Сильные удары', unit: ' g', type: 'scatter', color: '#f87171', points: strongPoints }
  ]
  if (showImpactVbat.value) {
    series.push({
      name: 'Vbat',
      unit: ' V',
      type: 'line',
      color: '#38bdf8',
      points: buildPoints(impacts.value, (event) => event.timestamp, (event) => event.vbat)
    })
  }
  return series.filter((item) => item.points.length > 0)
})

const recentTimeline = computed(() => {
  const events: Array<{ key: string; timestamp: string; title: string; detail: string; value: string }> = []
  for (const event of impacts.value.slice(0, 8)) {
    events.push({
      key: `impact-${event.id}`,
      timestamp: event.timestamp,
      title: event.severity === 'strong' ? 'Сильный удар' : 'Легкий удар',
      detail: 'Impact detector',
      value: formatNumber(event.acceleration, ' g')
    })
  }
  for (const row of sensors.value.slice(0, 8)) {
    events.push({
      key: `sensor-${row.id}`,
      timestamp: row.timestamp,
      title: 'Показания датчиков',
      detail: row.co2_ppm === null ? 'Среда' : `CO2 ${row.co2_ppm} ppm`,
      value: formatNumber(row.temperature, ' °C')
    })
  }
  for (const photo of photos.value.slice(0, 6)) {
    events.push({
      key: `photo-${photo.id}`,
      timestamp: photo.timestamp,
      title: `Фото: ${photoTriggerLabel(photo.trigger)}`,
      detail: 'MotionCamera',
      value: photo.distance_cm !== null ? formatNumber(photo.distance_cm, ' см') : '—'
    })
  }
  for (const event of leakEvents.value.slice(0, 6)) {
    events.push({
      key: `leak-${event.id}`,
      timestamp: event.timestamp,
      title: leakEventLabel(event.event_type),
      detail: 'WaterLeakSensor',
      value: event.temperature !== null ? formatNumber(event.temperature, ' °C') : '—'
    })
  }
  for (const cmd of irCommands.value.slice(0, 6)) {
    events.push({
      key: `ir-${cmd.id}`,
      timestamp: cmd.created_at,
      title: `ИК: ${irCommandLabel(cmd.command)}`,
      detail: irCommandStatusLabel(cmd.status),
      value: cmd.temperature !== null ? `${cmd.temperature} °C` : '—'
    })
  }
  return events
    .sort((left, right) => new Date(right.timestamp).getTime() - new Date(left.timestamp).getTime())
    .slice(0, 12)
})

const sensorFilterBadges = computed(() => buildBadges(sensorFilters, sensorFilterFields))
const impactFilterBadges = computed(() => {
  const badges = buildBadges(impactFilters, impactFilterFields)
  if (impactFilters.severity) {
    badges.unshift(`severity: ${impactFilters.severity}`)
  }
  return badges
})

// ── Load functions ───────────────────────────────────────────────────────────
async function loadAll(): Promise<void> {
  loading.value = true
  error.value = ''
  try {
    const [detailPayload, configPayload] = await Promise.all([
      api.request<DeviceDetail>(`/devices/${deviceUuid.value}`),
      api.request<DeviceConfigResponse>(`/devices/${deviceUuid.value}/config`)
    ])
    detail.value = detailPayload
    config.value = configPayload
    await reloadHistory()
    ensureActiveTabVisible()
  } catch (caught) {
    error.value = getApiRequestErrorMessage(caught, 'Не удалось загрузить устройство. Проверьте доступ и UUID.')
  } finally {
    loading.value = false
  }
}

async function reloadHistory(): Promise<void> {
  historyLoading.value = true
  error.value = ''
  try {
    const tasks: Promise<void>[] = [loadImpacts(), loadSensors()]
    if (isMotionCamera.value) tasks.push(loadPhotos())
    else if (isWaterLeakSensor.value) tasks.push(loadLeakEvents())
    else if (isIRController.value) tasks.push(loadIrCommands())
    await Promise.all(tasks)
    ensureActiveTabVisible()
  } catch (caught) {
    error.value = getApiRequestErrorMessage(caught, 'Не удалось загрузить историю устройства.')
  } finally {
    historyLoading.value = false
  }
}

const liveRefreshing = ref(false)

// Silent background refresh: re-pull the live header (metrics, last_seen, status)
// and the history for the current filters/period, without spinners or wiping the
// last good data on a transient error. Skipped while a user-initiated load runs.
async function refreshLive(): Promise<void> {
  if (liveRefreshing.value || loading.value || historyLoading.value || !deviceUuid.value) {
    return
  }
  liveRefreshing.value = true
  try {
    detail.value = await api.request<DeviceDetail>(`/devices/${deviceUuid.value}`)
    const tasks: Promise<void>[] = [loadImpacts(), loadSensors()]
    if (isMotionCamera.value) tasks.push(loadPhotos())
    else if (isWaterLeakSensor.value) tasks.push(loadLeakEvents())
    else if (isIRController.value) tasks.push(loadIrCommands())
    await Promise.all(tasks)
  } catch {
    // Background refresh keeps the last good data on transient errors.
  } finally {
    liveRefreshing.value = false
  }
}

async function loadImpacts(): Promise<void> {
  impactHistory.value = await api.request<ImpactHistoryResponse>(`/devices/${deviceUuid.value}/history/impacts`, {
    query: buildHistoryQuery({
      startAt: toApiDateTime(startInput.value),
      endAt: toApiDateTime(endInput.value),
      limit: historyLimit.value,
      offset: impactOffset.value,
      order: 'desc',
      filters: impactFilters
    })
  })
}

async function loadSensors(): Promise<void> {
  sensorHistory.value = await api.request<SensorHistoryResponse>(`/devices/${deviceUuid.value}/history/sensor-data`, {
    query: buildHistoryQuery({
      startAt: toApiDateTime(startInput.value),
      endAt: toApiDateTime(endInput.value),
      limit: historyLimit.value,
      offset: sensorOffset.value,
      order: 'desc',
      filters: sensorFilters
    })
  })
}

async function loadPhotos(): Promise<void> {
  photos.value = await api.request<MotionPhotoRead[]>(`/devices/${deviceUuid.value}/photos`, {
    query: { limit: 50 }
  })
}

async function loadLeakEvents(): Promise<void> {
  leakEvents.value = await api.request<LeakEventRead[]>(`/devices/${deviceUuid.value}/leaks`, {
    query: { limit: 100 }
  })
}

async function loadIrCommands(): Promise<void> {
  irCommands.value = await api.request<IRCommandRead[]>(`/devices/${deviceUuid.value}/ir/commands`, {
    query: { limit: 50 }
  })
}

async function sendIrCommand(command: string, temperature?: number): Promise<void> {
  irSendLoading.value = true
  error.value = ''
  try {
    const body: Record<string, unknown> = { command }
    if (command === 'set_temp' && temperature !== undefined) {
      body.temperature = temperature
    }
    await api.request<IRCommandRead>(`/devices/${deviceUuid.value}/ir/commands`, {
      method: 'POST',
      body
    })
    await loadIrCommands()
  } catch (caught) {
    error.value = getApiRequestErrorMessage(caught, 'Не удалось отправить ИК команду.')
  } finally {
    irSendLoading.value = false
  }
}

async function viewPhoto(photo: MotionPhotoRead): Promise<void> {
  if (photoViewLoading.value === photo.id) return
  photoViewLoading.value = photo.id
  error.value = ''
  try {
    const blobUrl = await api.fetchBlobUrl(`/devices/${deviceUuid.value}/photos/${photo.id}/file`)
    const win = window.open('', '_blank')
    if (win) {
      win.document.write(`<img src="${blobUrl}" style="max-width:100%;background:#000" alt="photo ${photo.id}" />`)
      setTimeout(() => URL.revokeObjectURL(blobUrl), 10_000)
    } else {
      const link = document.createElement('a')
      link.href = blobUrl
      link.download = photo.image_filename ?? `photo_${photo.id}.jpg`
      link.click()
      setTimeout(() => URL.revokeObjectURL(blobUrl), 3_000)
    }
  } catch (caught) {
    error.value = getApiRequestErrorMessage(caught, 'Не удалось загрузить фото.')
  } finally {
    photoViewLoading.value = null
  }
}

async function saveConfig(payload: JsonObject): Promise<void> {
  savingConfig.value = true
  error.value = ''
  try {
    config.value = await api.request<DeviceConfigResponse>(`/devices/${deviceUuid.value}/config`, {
      method: 'PUT',
      body: payload
    })
    if (detail.value) {
      detail.value = { ...detail.value, configuration: config.value.configuration }
    }
  } catch (caught) {
    error.value = getApiRequestErrorMessage(caught, 'Не удалось сохранить конфигурацию.')
  } finally {
    savingConfig.value = false
  }
}

async function shareDevice(): Promise<void> {
  if (!shareUsername.value) {
    return
  }

  shareLoading.value = true
  error.value = ''
  accessMessage.value = ''
  try {
    const result = await api.request<DeviceShareResponse>(`/devices/${deviceUuid.value}/share`, {
      method: 'POST',
      body: { username: shareUsername.value }
    })
    accessMessage.value = `Доступ выдан пользователю ${result.username}.`
    shareUsername.value = ''
  } catch (caught) {
    error.value = getApiRequestErrorMessage(caught, 'Не удалось поделиться устройством.')
  } finally {
    shareLoading.value = false
  }
}

async function deleteCurrentDevice(): Promise<void> {
  if (!detail.value || !window.confirm(`Удалить устройство "${detail.value.name}"?`)) {
    return
  }

  deletingDevice.value = true
  error.value = ''
  accessMessage.value = ''
  try {
    await api.request(`/devices/${deviceUuid.value}`, { method: 'DELETE' })
    await navigateTo('/')
  } catch (caught) {
    error.value = getApiRequestErrorMessage(caught, 'Не удалось удалить устройство.')
  } finally {
    deletingDevice.value = false
  }
}

// ── Time / filter helpers ────────────────────────────────────────────────────
function applyPreset(preset: TimePreset): void {
  timePreset.value = preset
  const range = resolvePresetRange(preset)
  if (range.startAt && range.endAt) {
    startInput.value = range.startAt
    endInput.value = range.endAt
  }
  applyHistoryFilters()
}

function applyHistoryFilters(): void {
  impactOffset.value = 0
  sensorOffset.value = 0
  void reloadHistory()
}

function clearSensorFilters(): void {
  for (const key of Object.keys(sensorFilters) as SensorFilterKey[]) {
    sensorFilters[key] = ''
  }
  applyHistoryFilters()
}

function clearImpactFilters(): void {
  for (const key of Object.keys(impactFilters) as ImpactFilterKey[]) {
    impactFilters[key] = ''
  }
  applyHistoryFilters()
}

function nextImpactPage(): void {
  impactOffset.value += historyLimit.value
  void reloadHistory()
}

function prevImpactPage(): void {
  impactOffset.value = Math.max(0, impactOffset.value - historyLimit.value)
  void reloadHistory()
}

function nextSensorPage(): void {
  sensorOffset.value += historyLimit.value
  void reloadHistory()
}

function prevSensorPage(): void {
  sensorOffset.value = Math.max(0, sensorOffset.value - historyLimit.value)
  void reloadHistory()
}

// ── Label helpers ────────────────────────────────────────────────────────────
function leakEventLabel(eventType: string): string {
  const labels: Record<string, string> = {
    temp_high: 'Перегрев',
    temp_low: 'Переохлаждение',
    leak: 'Протечка',
    pressure_high: 'Давление выше нормы',
    pressure_low: 'Давление ниже нормы'
  }
  return labels[eventType] ?? eventType
}

function leakEventTone(eventType: string): 'red' | 'yellow' | 'slate' {
  if (eventType === 'leak') return 'red'
  if (eventType === 'temp_high' || eventType === 'pressure_high') return 'yellow'
  return 'slate'
}

function irCommandLabel(command: string): string {
  const labels: Record<string, string> = { on: 'Включить', off: 'Выключить', set_temp: 'Установить температуру' }
  return labels[command] ?? command
}

function irCommandStatusLabel(status: string): string {
  const labels: Record<string, string> = { pending: 'ожидает', delivered: 'доставлено', cancelled: 'отменено' }
  return labels[status] ?? status
}

function irCommandStatusTone(status: string): 'green' | 'yellow' | 'slate' {
  if (status === 'delivered') return 'green'
  if (status === 'pending') return 'yellow'
  return 'slate'
}

function photoTriggerLabel(trigger: string): string {
  const labels: Record<string, string> = { motion: 'движение', alarm: 'тревога', manual: 'вручную' }
  return labels[trigger] ?? trigger
}

// ── Chart helpers ────────────────────────────────────────────────────────────
function buildPoints<T>(
  rows: T[],
  getTimestamp: (row: T) => string,
  getValue: (row: T) => string | number | null | undefined,
  getSeverity?: (row: T) => string | null | undefined
): ChartPoint[] {
  return rows
    .map((row) => {
      const value = toNumericValue(getValue(row))
      return value === null
        ? null
        : { timestamp: getTimestamp(row), value, severity: getSeverity?.(row) }
    })
    .filter((point): point is ChartPoint => point !== null)
}

function toNumericValue(value: string | number | null | undefined): number | null {
  if (value === null || value === undefined || value === '') return null
  const numeric = Number(value)
  return Number.isFinite(numeric) ? numeric : null
}

function buildBadges(
  form: Partial<Record<string, string>>,
  fields: Array<{ key: string; label: string }>
): string[] {
  return fields.filter((field) => form[field.key]).map((field) => `${field.label}: ${form[field.key]}`)
}

function ensureActiveTabVisible(): void {
  if (!tabs.value.some((tab) => tab.key === activeTab.value)) {
    activeTab.value = 'overview'
  }
}

watch(tabs, ensureActiveTabVisible)

const notifications = useUserNotifications()

// Instant refresh when an impact for *this* device arrives over the websocket,
// plus a steady silent poll so all panels stay live without manual refresh.
watch(notifications.lastEvent, (event) => {
  if (event && event.device_uuid === deviceUuid.value) {
    void refreshLive()
  }
})

usePolling(refreshLive, DEVICE_POLL_MS)

onMounted(() => {
  void loadAll()
})
</script>
