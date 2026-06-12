export type ApiStatus = 'ok' | 'error' | 'info' | 'warning'

export interface ApiEnvelope<T> {
  status: ApiStatus
  message: string
  data: T | null
}

export interface HealthPayload {
  service: string
  version: string
}

export interface UserRead {
  uuid: string
  username: string
  role: string
  theme: string
  is_active: boolean
  created_at: string
}

export interface TokenBundleResponse {
  session_uuid: string
  access_token: string
  refresh_token: string
  token_type: string
  access_expires_in: number
  refresh_expires_in: number
}

export interface UserAuthResponse extends TokenBundleResponse {
  user: UserRead
}

export interface UserSessionRead {
  uuid: string
  created_at: string
  expires_at: string
  is_current: boolean
}

export type JsonValue =
  | null
  | string
  | number
  | boolean
  | JsonValue[]
  | { [key: string]: JsonValue }

export type JsonObject = Record<string, JsonValue>

export interface DeviceListItem {
  uuid: string
  name: string
  device_type: string
  hardware_hash: string
  access_level: string
  owner_username: string | null
  is_authorized: boolean
  battery_level: string | number | null
  last_seen: string | null
  created_at: string
  configuration: JsonObject
  last_status_payload: JsonObject
}

export interface DeviceClaimResponse {
  device: DeviceListItem
}

export interface DeviceConfigResponse {
  device_uuid: string
  device_type: string
  configuration: JsonObject
}

export interface DeviceShareResponse {
  device_uuid: string
  username: string
  access_level: string
}

export interface ImpactEventRead {
  id: number
  device_uuid: string
  timestamp: string
  acceleration: string | number
  severity: string
  vbat: string | number | null
  payload: JsonObject
}

export interface SensorDataRead {
  id: number
  device_uuid: string
  timestamp: string
  temperature: string | number | null
  humidity: string | number | null
  pressure: string | number | null
  co2_ppm: number | null
  vbat: string | number | null
  rssi: number | null
  payload: JsonObject
}

export interface HistoryResponse<T> {
  items: T[]
  total: number
  total_available: number
  limit: number
  offset: number
  has_more: boolean
  available_from: string | null
  available_to: string | null
}

export type ImpactHistoryResponse = HistoryResponse<ImpactEventRead>
export type SensorHistoryResponse = HistoryResponse<SensorDataRead>
export type LeakHistoryResponse = HistoryResponse<LeakEventRead>
export type PhotoHistoryResponse = HistoryResponse<MotionPhotoRead>

export interface DeviceDetail extends DeviceListItem {
  registration_payload: JsonObject
  recent_impacts: ImpactEventRead[]
  recent_sensor_data: SensorDataRead[]
  recent_photos: MotionPhotoRead[]
  recent_leak_events: LeakEventRead[]
}

export interface MotionPhotoRead {
  id: number
  device_uuid: string
  timestamp: string
  trigger: string
  distance_cm: string | number | null
  baseline_cm: string | number | null
  image_filename: string | null
  image_mime_type: string | null
  image_size_bytes: number | null
  stored_on_sd: boolean
  payload: JsonObject
}

export interface LeakEventRead {
  id: number
  device_uuid: string
  timestamp: string
  event_type: string
  temperature: string | number | null
  humidity: string | number | null
  pressure: string | number | null
  adc_value: number | null
  payload: JsonObject
}

export interface IRCommandRead {
  id: number
  device_uuid: string
  command: string
  temperature: number | null
  status: string
  created_at: string
  delivered_at: string | null
}

// ── Topology: objects → rooms → device placements ────────────────────────────
export interface PlacementRead {
  uuid: string
  room_uuid: string
  device_uuid: string
  device_name: string | null
  device_type: string | null
  pos_x: number
  pos_y: number
  label: string | null
}

export interface RoomRead {
  uuid: string
  object_uuid: string
  name: string
  has_plan: boolean
  created_at: string
  placements: PlacementRead[]
}

export interface ObjectListItem {
  uuid: string
  name: string
  description: string | null
  is_owner: boolean
  owner_username: string | null
  room_count: number
  device_count: number
  created_at: string
}

export interface ObjectDetail {
  uuid: string
  name: string
  description: string | null
  is_owner: boolean
  owner_username: string | null
  created_at: string
  rooms: RoomRead[]
}

export interface PlaceableDevice {
  uuid: string
  name: string
  device_type: string
  access_level: string
  placed_object_uuid: string | null
  placed_object_name: string | null
  placed_room_uuid: string | null
  placed_room_name: string | null
}

export interface AlertLocation {
  object_uuid: string
  object_name: string
  room_uuid: string
  room_name: string
  label: string | null
  pos_x: number
  pos_y: number
}

export interface AlertMessage {
  type: 'alert'
  kind: 'impact' | 'leak' | 'motion' | 'air'
  severity: string
  device_uuid: string
  device_name: string
  description: string
  location: AlertLocation | null
  at: string
  acceleration?: number | null
  distance_cm?: number | null
  photo_id?: number | null
  metric?: string | null
  value?: number | null
  threshold?: number | null
}
