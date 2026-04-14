# План создания базы данных (PostgreSQL + Async SQLAlchemy + Alembic)

Этот план описывает процесс настройки асинхронного взаимодействия с PostgreSQL для авторизации пользователей дашборда (JWT), регистрации устройств и совместного доступа к ним.

## Architecture & Tech Stack

- **DB:** PostgreSQL
- **ORM:** SQLAlchemy 2.0 (Async)
- **Driver:** `asyncpg`
- **Migrations:** Alembic (Async template)
- **Auth:** JWT (Access + Refresh tokens)
- **ID System:** Везде используются **UUID** вместо инкрементальных ID.

## DB Connection String
```
postgres+asyncpg://postgres:CHANGE_ME@127.0.0.1:5876/postgres
```

**Метод авторизации Dashboard:** Реализация JWT с Access Token (30 мин) и Refresh Token (1 год).
**Совместный доступ:** Добавлена таблица для связи "Многие-ко-Многим" между пользователями и устройствами.

## Proposed Changes

### 1. Инфраструктура БД (Core)

#### [NEW] [database.py](file:///c:/Users/my/Desktop/py/diplom/Public/backend/src/database.py)
- Настройка `AsyncEngine` с использованием предоставленной строки подключения.
- Базовый класс `Base` (DeclarativeBase).

### 2. Схема данных (Models)

#### [NEW] [user.py](file:///c:/Users/my/Desktop/py/diplom/Public/backend/src/models/user.py)
- **User**: `uuid` (PK), `username`, `password_hash`, `role`, `is_active`.
- **UserSession**: `uuid`, `user_uuid` (FK), `refresh_token_hash`, `expires_at`, `created_at`. (Для хранения долгоживущих сессий).

#### [NEW] [device.py](file:///c:/Users/my/Desktop/py/diplom/Public/backend/src/models/device.py)
- **DeviceType**: `id`, `name` (ImpactDetector, AirStation и др.), `description`.
- **Device**: `uuid` (PK), `name`, `type_id` (FK), `hardware_hash`, `is_authorized`, `battery_level`, `last_seen`.
- **UserDeviceAccess**: Связующая таблица (User UUID <-> Device UUID) для управления правами (Owner/Viewer).

#### [NEW] [history.py](file:///c:/Users/my/Desktop/py/diplom/Public/backend/src/models/history.py)
- **SensorData**: `id`, `device_uuid` (FK), `timestamp`, `temperature`, `humidity`, `pressure`, `gas_level`, `vbat`, `rssi`.
- **ImpactEvents**: `id`, `device_uuid` (FK), `timestamp`, `acceleration` (magnitude), `severity` (light/strong), `vbat`. (Поля синхронизированы с текущей реализацией в `impact_detection`).

### 3. Миграции (Alembic)

- Настройка `env.py` для асинхронной работы с метаданными новых моделей.

---

## Verification Plan

### Automated Tests
- Проверка миграций: `alembic upgrade head`.
- Тест асинхронного подключения к предоставленному серверу PostgreSQL.
