# Backend API Tests

Этот файл описывает, как запускать тесты для `Public/backend` локально и как подключить их к GitHub Actions, чтобы они выполнялись после каждого `push` и `pull_request`.

## Что уже добавлено

- `tests/` — интеграционные тесты API.
- `pytest.ini` — конфигурация `pytest`.
- `requirements-dev.txt` — backend-зависимости для разработки и тестов.
- `.github/workflows/backend-tests.yml` — CI workflow для GitHub Actions.

## Локальный запуск тестов

1. Подготовьте отдельную PostgreSQL базу для тестов.
2. Перед запуском укажите строку подключения:

```powershell
$env:DATABASE_URL="postgresql+asyncpg://postgres:postgres@127.0.0.1:5432/diplom_test"
```

3. Установите зависимости:

```powershell
cd Public/backend
pip install -r requirements-dev.txt
```

4. Примените миграции:

```powershell
alembic upgrade head
```

5. Запустите тесты:

```powershell
pytest -q
```

Тесты сами создают временную schema в PostgreSQL и удаляют ее после завершения, поэтому не мешают основной схеме базы.

## Что именно проверяют тесты

- регистрация, логин, refresh и logout пользователя;
- claim flow устройства;
- повторная регистрация устройства после claim;
- выдача device token через `/devices/register` и `/devices/auth`;
- прием `heartbeat`, `impact`, `air/data`, `air/status`;
- чтение списка устройств, истории и конфигурации;
- обновление конфигурации устройства из dashboard.

## Автозапуск после push

Workflow уже лежит в `.github/workflows/backend-tests.yml`. GitHub Actions автоматически подхватывает его, если файл закоммичен в репозиторий.

Что делает workflow:

1. Поднимает `PostgreSQL 16` как service container.
2. Устанавливает Python `3.12`.
3. Ставит зависимости из `requirements-dev.txt`.
4. Прогоняет `alembic upgrade head`.
5. Запускает `pytest -q`.

## Что добавить в git

Если хотите вручную проверить, что все нужные файлы попали в индекс, используйте:

```powershell
git add Public/backend/requirements-dev.txt
git add Public/backend/pytest.ini
git add Public/backend/tests
git add Public/backend/README.md
git add .github/workflows/backend-tests.yml
```

Потом зафиксируйте изменения:

```powershell
git commit -m "Add backend API tests and CI workflow"
git push origin <your-branch>
```

После `push` GitHub сам запустит workflow на этой ветке.

## Если CI не запускается

- Проверьте, что репозиторий находится на GitHub.
- Проверьте, что файл лежит именно по пути `.github/workflows/backend-tests.yml`.
- Убедитесь, что Actions не отключены в настройках репозитория.
- Если используете другой git-хостинг, workflow нужно адаптировать под его CI-систему.

## Docker запуск backend

В каталоге `Public/backend` теперь есть:

- `Dockerfile` — образ backend.
- `docker-compose.yml` — запуск только API, без контейнера базы данных.

Перед запуском создайте `.env` рядом с `docker-compose.yml` и задайте минимум:

```env
DATABASE_URL=postgresql+asyncpg://user:password@host:5432/dbname
SECRET_KEY=change-me-before-production
BACKEND_PORT=8000
```

Запуск:

```powershell
cd Public/backend
docker compose up --build -d
```

Что делает контейнер:

- ставит Python-зависимости;
- применяет `alembic upgrade head`;
- запускает `uvicorn main:app --host 0.0.0.0 --port 8000`.

После старта API будет доступен на:

- `http://localhost:8000`
- `http://localhost:8000/docs`
