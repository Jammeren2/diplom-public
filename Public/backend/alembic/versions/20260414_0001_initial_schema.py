"""Initial database schema."""

from __future__ import annotations

from alembic import op
import sqlalchemy as sa
from sqlalchemy.dialects import postgresql

# revision identifiers, used by Alembic.
revision = "20260414_0001"
down_revision = None
branch_labels = None
depends_on = None


def upgrade() -> None:
    op.create_table(
        "device_types",
        sa.Column("id", sa.Integer(), autoincrement=True, nullable=False),
        sa.Column("name", sa.String(length=64), nullable=False),
        sa.Column("description", sa.Text(), nullable=True),
        sa.PrimaryKeyConstraint("id", name=op.f("pk_device_types")),
        sa.UniqueConstraint("name", name=op.f("uq_device_types_name")),
    )
    op.create_index(op.f("ix_device_types_name"), "device_types", ["name"], unique=False)

    op.create_table(
        "users",
        sa.Column("uuid", postgresql.UUID(as_uuid=True), nullable=False),
        sa.Column("username", sa.String(length=64), nullable=False),
        sa.Column("password_hash", sa.String(length=255), nullable=False),
        sa.Column("role", sa.String(length=32), server_default="viewer", nullable=False),
        sa.Column("is_active", sa.Boolean(), server_default="true", nullable=False),
        sa.Column("created_at", sa.DateTime(timezone=True), server_default=sa.text("now()"), nullable=False),
        sa.PrimaryKeyConstraint("uuid", name=op.f("pk_users")),
        sa.UniqueConstraint("username", name=op.f("uq_users_username")),
    )
    op.create_index(op.f("ix_users_username"), "users", ["username"], unique=False)

    op.create_table(
        "devices",
        sa.Column("uuid", postgresql.UUID(as_uuid=True), nullable=False),
        sa.Column("name", sa.String(length=128), nullable=False),
        sa.Column("type_id", sa.Integer(), nullable=False),
        sa.Column("hardware_hash", sa.String(length=128), nullable=False),
        sa.Column("is_authorized", sa.Boolean(), server_default="false", nullable=False),
        sa.Column("battery_level", sa.Numeric(precision=5, scale=2), nullable=True),
        sa.Column("last_seen", sa.DateTime(timezone=True), nullable=True),
        sa.Column("created_at", sa.DateTime(timezone=True), server_default=sa.text("now()"), nullable=False),
        sa.ForeignKeyConstraint(["type_id"], ["device_types.id"], name=op.f("fk_devices_type_id_device_types"), ondelete="RESTRICT"),
        sa.PrimaryKeyConstraint("uuid", name=op.f("pk_devices")),
        sa.UniqueConstraint("hardware_hash", name=op.f("uq_devices_hardware_hash")),
    )
    op.create_index(op.f("ix_devices_hardware_hash"), "devices", ["hardware_hash"], unique=False)
    op.create_index(op.f("ix_devices_last_seen"), "devices", ["last_seen"], unique=False)
    op.create_index(op.f("ix_devices_type_id"), "devices", ["type_id"], unique=False)

    op.create_table(
        "impact_events",
        sa.Column("id", sa.BigInteger(), autoincrement=True, nullable=False),
        sa.Column("device_uuid", postgresql.UUID(as_uuid=True), nullable=False),
        sa.Column("timestamp", sa.DateTime(timezone=True), server_default=sa.text("now()"), nullable=False),
        sa.Column("acceleration", sa.Numeric(precision=10, scale=4), nullable=False),
        sa.Column("severity", sa.String(length=16), nullable=False),
        sa.Column("vbat", sa.Numeric(precision=6, scale=3), nullable=True),
        sa.CheckConstraint("severity IN ('light', 'strong')", name=op.f("ck_impact_events_impact_event_severity")),
        sa.ForeignKeyConstraint(
            ["device_uuid"],
            ["devices.uuid"],
            name=op.f("fk_impact_events_device_uuid_devices"),
            ondelete="CASCADE",
        ),
        sa.PrimaryKeyConstraint("id", name=op.f("pk_impact_events")),
    )
    op.create_index("ix_impact_events_device_timestamp", "impact_events", ["device_uuid", "timestamp"], unique=False)

    op.create_table(
        "sensor_data",
        sa.Column("id", sa.BigInteger(), autoincrement=True, nullable=False),
        sa.Column("device_uuid", postgresql.UUID(as_uuid=True), nullable=False),
        sa.Column("timestamp", sa.DateTime(timezone=True), server_default=sa.text("now()"), nullable=False),
        sa.Column("temperature", sa.Numeric(precision=5, scale=2), nullable=True),
        sa.Column("humidity", sa.Numeric(precision=5, scale=2), nullable=True),
        sa.Column("pressure", sa.Numeric(precision=8, scale=2), nullable=True),
        sa.Column("gas_level", sa.Numeric(precision=8, scale=2), nullable=True),
        sa.Column("vbat", sa.Numeric(precision=6, scale=3), nullable=True),
        sa.Column("rssi", sa.Integer(), nullable=True),
        sa.ForeignKeyConstraint(
            ["device_uuid"],
            ["devices.uuid"],
            name=op.f("fk_sensor_data_device_uuid_devices"),
            ondelete="CASCADE",
        ),
        sa.PrimaryKeyConstraint("id", name=op.f("pk_sensor_data")),
    )
    op.create_index("ix_sensor_data_device_timestamp", "sensor_data", ["device_uuid", "timestamp"], unique=False)

    op.create_table(
        "user_device_access",
        sa.Column("user_uuid", postgresql.UUID(as_uuid=True), nullable=False),
        sa.Column("device_uuid", postgresql.UUID(as_uuid=True), nullable=False),
        sa.Column("access_level", sa.String(length=16), server_default="viewer", nullable=False),
        sa.Column("granted_at", sa.DateTime(timezone=True), server_default=sa.text("now()"), nullable=False),
        sa.CheckConstraint("access_level IN ('owner', 'viewer')", name=op.f("ck_user_device_access_user_device_access_level")),
        sa.ForeignKeyConstraint(["device_uuid"], ["devices.uuid"], name=op.f("fk_user_device_access_device_uuid_devices"), ondelete="CASCADE"),
        sa.ForeignKeyConstraint(["user_uuid"], ["users.uuid"], name=op.f("fk_user_device_access_user_uuid_users"), ondelete="CASCADE"),
        sa.PrimaryKeyConstraint("user_uuid", "device_uuid", name=op.f("pk_user_device_access")),
    )
    op.create_index(op.f("ix_user_device_access_device_uuid"), "user_device_access", ["device_uuid"], unique=False)

    op.create_table(
        "user_sessions",
        sa.Column("uuid", postgresql.UUID(as_uuid=True), nullable=False),
        sa.Column("user_uuid", postgresql.UUID(as_uuid=True), nullable=False),
        sa.Column("refresh_token_hash", sa.String(length=255), nullable=False),
        sa.Column("expires_at", sa.DateTime(timezone=True), nullable=False),
        sa.Column("created_at", sa.DateTime(timezone=True), server_default=sa.text("now()"), nullable=False),
        sa.ForeignKeyConstraint(["user_uuid"], ["users.uuid"], name=op.f("fk_user_sessions_user_uuid_users"), ondelete="CASCADE"),
        sa.PrimaryKeyConstraint("uuid", name=op.f("pk_user_sessions")),
        sa.UniqueConstraint("refresh_token_hash", name=op.f("uq_user_sessions_refresh_token_hash")),
    )
    op.create_index(op.f("ix_user_sessions_expires_at"), "user_sessions", ["expires_at"], unique=False)
    op.create_index(op.f("ix_user_sessions_user_uuid"), "user_sessions", ["user_uuid"], unique=False)


def downgrade() -> None:
    op.drop_index(op.f("ix_user_sessions_user_uuid"), table_name="user_sessions")
    op.drop_index(op.f("ix_user_sessions_expires_at"), table_name="user_sessions")
    op.drop_table("user_sessions")

    op.drop_index(op.f("ix_user_device_access_device_uuid"), table_name="user_device_access")
    op.drop_table("user_device_access")

    op.drop_index("ix_sensor_data_device_timestamp", table_name="sensor_data")
    op.drop_table("sensor_data")

    op.drop_index("ix_impact_events_device_timestamp", table_name="impact_events")
    op.drop_table("impact_events")

    op.drop_index(op.f("ix_devices_type_id"), table_name="devices")
    op.drop_index(op.f("ix_devices_last_seen"), table_name="devices")
    op.drop_index(op.f("ix_devices_hardware_hash"), table_name="devices")
    op.drop_table("devices")

    op.drop_index(op.f("ix_users_username"), table_name="users")
    op.drop_table("users")

    op.drop_index(op.f("ix_device_types_name"), table_name="device_types")
    op.drop_table("device_types")
