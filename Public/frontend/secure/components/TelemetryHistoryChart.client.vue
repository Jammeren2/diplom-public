<template>
  <section class="panel overflow-hidden">
    <div class="flex flex-col gap-3 border-b border-white/10 p-4 lg:flex-row lg:items-start lg:justify-between">
      <div>
        <p class="label">{{ title }}</p>
        <h2 class="mt-1 text-xl font-semibold text-white">{{ headline }}</h2>
        <p v-if="subtitle" class="mt-1 text-sm text-slate-400">{{ subtitle }}</p>
      </div>
      <div v-if="seriesStats.length" class="flex flex-wrap gap-2">
        <span
          v-for="stat in seriesStats"
          :key="stat.name"
          class="rounded-md border border-white/10 bg-white/[0.04] px-3 py-1.5 text-xs text-slate-300"
        >
          {{ stat.name }}: <span class="font-semibold text-white">{{ stat.latest }}</span>
        </span>
      </div>
    </div>

    <div v-if="hasData" class="p-4">
      <div ref="chartElement" class="h-[360px] w-full min-w-0" />
      <div class="mt-4 grid gap-3 text-xs text-slate-400 md:grid-cols-4">
        <div v-for="stat in seriesStats" :key="`${stat.name}-stats`" class="rounded-md border border-white/10 bg-white/[0.03] p-3">
          <div class="font-semibold text-white">{{ stat.name }}</div>
          <div class="mt-2 grid gap-1">
            <span>min: {{ stat.min }}</span>
            <span>avg: {{ stat.avg }}</span>
            <span>max: {{ stat.max }}</span>
          </div>
        </div>
      </div>
    </div>

    <div v-else class="p-6 text-sm text-slate-400">
      {{ emptyText }}
    </div>
  </section>
</template>

<script setup lang="ts">
import { BarChart, LineChart, ScatterChart } from 'echarts/charts'
import {
  DataZoomComponent,
  GridComponent,
  LegendComponent,
  TooltipComponent,
  TransformComponent
} from 'echarts/components'
import * as echarts from 'echarts/core'
import { CanvasRenderer } from 'echarts/renderers'
import type { EChartsType } from 'echarts/core'
import { formatDate, formatNumber } from '~/utils/format'

interface TelemetryChartPoint {
  timestamp: string
  value: number
  severity?: string | null
}

interface TelemetryChartSeries {
  name: string
  unit?: string
  type?: 'line' | 'bar' | 'scatter'
  color?: string
  smooth?: boolean
  points: TelemetryChartPoint[]
}

const props = withDefaults(
  defineProps<{
    title: string
    headline: string
    subtitle?: string
    series: TelemetryChartSeries[]
    emptyText?: string
  }>(),
  {
    subtitle: '',
    emptyText: 'Нет данных по выбранному фильтру.'
  }
)

echarts.use([
  BarChart,
  LineChart,
  ScatterChart,
  GridComponent,
  TooltipComponent,
  LegendComponent,
  DataZoomComponent,
  TransformComponent,
  CanvasRenderer
])

const chartElement = ref<HTMLDivElement | null>(null)
let chart: EChartsType | null = null

const nonEmptySeries = computed(() =>
  props.series
    .map((item) => ({
      ...item,
      points: item.points
        .filter((point) => Number.isFinite(point.value) && Boolean(point.timestamp))
        .sort((left, right) => new Date(left.timestamp).getTime() - new Date(right.timestamp).getTime())
    }))
    .filter((item) => item.points.length > 0)
)

const hasData = computed(() => nonEmptySeries.value.length > 0)

const seriesStats = computed(() =>
  nonEmptySeries.value.map((item) => {
    const values = item.points.map((point) => point.value)
    const latest = item.points.at(-1)
    const min = Math.min(...values)
    const max = Math.max(...values)
    const avg = values.reduce((sum, value) => sum + value, 0) / values.length
    return {
      name: item.name,
      latest: latest ? formatNumber(latest.value, item.unit ?? '') : 'нет данных',
      min: formatNumber(min, item.unit ?? ''),
      max: formatNumber(max, item.unit ?? ''),
      avg: formatNumber(avg, item.unit ?? '')
    }
  })
)

onMounted(() => {
  setupChart()
  window.addEventListener('resize', resizeChart)
})

onBeforeUnmount(() => {
  window.removeEventListener('resize', resizeChart)
  disposeChart()
})

// The container div exists only while hasData is true (v-if), so the ECharts
// instance must follow the element: init when it appears, dispose when it goes.
watch(chartElement, (element) => {
  if (element) {
    setupChart()
  } else {
    disposeChart()
  }
})

watch(
  () => props.series,
  () => {
    void nextTick(renderChart)
  },
  { deep: true }
)

function setupChart(): void {
  if (!chartElement.value || chart) {
    return
  }
  chart = echarts.init(chartElement.value, 'dark', { renderer: 'canvas' })
  renderChart()
}

function disposeChart(): void {
  chart?.dispose()
  chart = null
}

function renderChart(): void {
  if (!chart || !hasData.value) {
    chart?.clear()
    return
  }

  chart.setOption({
    backgroundColor: 'transparent',
    // Series are replaced (replaceMerge) on every live refresh; without this
    // ECharts would replay the entry animation each time the data updates.
    animation: false,
    color: nonEmptySeries.value.map((item) => item.color).filter(Boolean),
    grid: {
      left: 48,
      right: 24,
      top: 46,
      bottom: 74
    },
    legend: {
      top: 8,
      textStyle: {
        color: '#cbd5e1'
      }
    },
    tooltip: {
      trigger: 'axis',
      axisPointer: {
        type: 'cross'
      },
      formatter: tooltipFormatter
    },
    xAxis: {
      type: 'time',
      axisLabel: {
        color: '#94a3b8'
      },
      axisLine: {
        lineStyle: {
          color: 'rgba(148, 163, 184, 0.35)'
        }
      },
      splitLine: {
        show: false
      }
    },
    yAxis: {
      type: 'value',
      scale: true,
      axisLabel: {
        color: '#94a3b8'
      },
      splitLine: {
        lineStyle: {
          color: 'rgba(148, 163, 184, 0.16)'
        }
      }
    },
    dataZoom: [
      {
        type: 'inside',
        throttle: 40
      },
      {
        type: 'slider',
        height: 26,
        bottom: 22,
        borderColor: 'rgba(148, 163, 184, 0.18)',
        textStyle: {
          color: '#94a3b8'
        }
      }
    ],
    series: nonEmptySeries.value.map((item) => ({
      name: item.name,
      type: item.type ?? 'line',
      smooth: item.smooth ?? (item.type !== 'bar'),
      symbolSize: item.type === 'scatter' ? 10 : 6,
      showSymbol: item.points.length <= 80,
      emphasis: {
        focus: 'series'
      },
      itemStyle: {
        color: item.color
      },
      lineStyle: {
        width: 2.5
      },
      data: item.points.map((point) => ({
        value: [point.timestamp, point.value],
        severity: point.severity
      }))
    }))
    // setOption merges by default and never removes series, so deselecting a
    // metric would leave its line on the chart; replace the series list instead.
  }, { replaceMerge: ['series'] })
}

function resizeChart(): void {
  chart?.resize()
}

function tooltipFormatter(params: unknown): string {
  const rows = Array.isArray(params) ? params : [params]
  const first = rows[0] as { value?: [string, number] } | undefined
  const timestamp = first?.value?.[0]
  const body = rows
    .map((row) => {
      const item = row as { marker?: string; seriesName?: string; value?: [string, number]; data?: { severity?: string } }
      const value = item.value?.[1]
      const series = nonEmptySeries.value.find((candidate) => candidate.name === item.seriesName)
      const formattedValue = value === undefined ? 'нет данных' : formatNumber(value, series?.unit ?? '')
      const severity = item.data?.severity ? ` · ${item.data.severity}` : ''
      return `${item.marker ?? ''}${item.seriesName ?? ''}: <b>${formattedValue}</b>${severity}`
    })
    .join('<br/>')

  return `<div>${timestamp ? formatDate(timestamp) : ''}</div>${body}`
}
</script>
