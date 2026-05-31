"""Add Redabyq devices: motion camera, IR controller, water leak sensor.

Seeds the three new device types and creates their dedicated tables:
motion_photos, leak_events, ir_commands and the device interaction table device_links.
"""

from __future__ import annotations

from alembic import op
import sqlalchemy as sa
from sqlalchemy.dialects import postgresql

# revision identifiers, used by Alembic.
revision = "20260531_0008"
down_revision = "20260424_0007"
branch_labels = None
depends_on = None


def upgrade() -> None:
    op.execute(
        sa.text(
            """
            INSERT INTO device_types (name, description)
            VALUES
                ('MotionCamera', 'Ultrasonic motion sensor with photo capture (ESP32-CAM + HY-SRF05)'),
                ('IRController', 'Infrared air-conditioner controller (Electra protocol)'),
                ('WaterLeakSensor', 'Temperature and water-leak sensor (BME/BMP280 + HW-038)')
            ON CONFLICT (name) DO NOTHING
            """
        )
    )

    op.create_table(
        "motion_photos",
        sa.Column("id", sa.BigInteger(), autoincrement=True, nullable=False),
        sa.Column("device_uuid", postgresql.UUID(as_uuid=True), nullable=False),
        sa.Column("timestamp", sa.DateTime(timezone=True), server_default=sa.func.now(), nullable=False),
        sa.Column("trigger", sa.String(length=16), server_default=sa.text("'motion'"), nullable=False),
        sa.Column("distance_cm", sa.Numeric(precision=7, scale=2), nullable=True),
        sa.Column("baseline_cm", sa.Numeric(precision=7, scale=2), nullable=True),
        sa.Column("image_path", sa.String(length=512), nullable=True),
        sa.Column("image_filename", sa.String(length=255), nullable=True),
        sa.Column("image_mime_type", sa.String(length=100), nullable=True),
        sa.Column("image_size_bytes", sa.BigInteger(), nullable=True),
        sa.Column("stored_on_sd", sa.Boolean(), server_default=sa.text("false"), nullable=False),
        sa.Column("payload", postgresql.JSONB(astext_type=sa.Text()), server_default=sa.text("'{}'::jsonb"), nullable=False),
        sa.CheckConstraint("trigger IN ('motion', 'alarm', 'manual')", name="motion_photo_trigger"),
        sa.ForeignKeyConstraint(["device_uuid"], ["devices.uuid"], name="fk_motion_photos_device_uuid_devices", ondelete="CASCADE"),
        sa.PrimaryKeyConstraint("id", name="pk_motion_photos"),
    )
    op.create_index("ix_motion_photos_device_timestamp", "motion_photos", ["device_uuid", "timestamp"])

    op.create_table(
        "leak_events",
        sa.Column("id", sa.BigInteger(), autoincrement=True, nullable=False),
        sa.Column("device_uuid", postgresql.UUID(as_uuid=True), nullable=False),
        sa.Column("timestamp", sa.DateTime(timezone=True), server_default=sa.func.now(), nullable=False),
        sa.Column("event_type", sa.String(length=16), nullable=False),
        sa.Column("temperature", sa.Numeric(precision=5, scale=2), nullable=True),
        sa.Column("humidity", sa.Numeric(precision=5, scale=2), nullable=True),
        sa.Column("pressure", sa.Numeric(precision=8, scale=2), nullable=True),
        sa.Column("adc_value", sa.Integer(), nullable=True),
        sa.Column("payload", postgresql.JSONB(astext_type=sa.Text()), server_default=sa.text("'{}'::jsonb"), nullable=False),
        sa.CheckConstraint(
            "event_type IN ('temp_high', 'temp_low', 'leak', 'pressure_high', 'pressure_low')",
            name="leak_event_type",
        ),
        sa.ForeignKeyConstraint(["device_uuid"], ["devices.uuid"], name="fk_leak_events_device_uuid_devices", ondelete="CASCADE"),
        sa.PrimaryKeyConstraint("id", name="pk_leak_events"),
    )
    op.create_index("ix_leak_events_device_timestamp", "leak_events", ["device_uuid", "timestamp"])

    op.create_table(
        "ir_commands",
        sa.Column("id", sa.BigInteger(), autoincrement=True, nullable=False),
        sa.Column("device_uuid", postgresql.UUID(as_uuid=True), nullable=False),
        sa.Column("command", sa.String(length=16), nullable=False),
        sa.Column("temperature", sa.Integer(), nullable=True),
        sa.Column("status", sa.String(length=16), server_default=sa.text("'pending'"), nullable=False),
        sa.Column("created_at", sa.DateTime(timezone=True), server_default=sa.func.now(), nullable=False),
        sa.Column("delivered_at", sa.DateTime(timezone=True), nullable=True),
        sa.Column("payload", postgresql.JSONB(astext_type=sa.Text()), server_default=sa.text("'{}'::jsonb"), nullable=False),
        sa.CheckConstraint("command IN ('on', 'off', 'set_temp')", name="ir_command_action"),
        sa.CheckConstraint("status IN ('pending', 'delivered')", name="ir_command_status"),
        sa.ForeignKeyConstraint(["device_uuid"], ["devices.uuid"], name="fk_ir_commands_device_uuid_devices", ondelete="CASCADE"),
        sa.PrimaryKeyConstraint("id", name="pk_ir_commands"),
    )
    op.create_index("ix_ir_commands_device_status", "ir_commands", ["device_uuid", "status"])

    op.create_table(
        "device_links",
        sa.Column("id", sa.BigInteger(), autoincrement=True, nullable=False),
        sa.Column("source_device_uuid", postgresql.UUID(as_uuid=True), nullable=False),
        sa.Column("target_device_uuid", postgresql.UUID(as_uuid=True), nullable=False),
        sa.Column("action", sa.String(length=32), server_default=sa.text("'capture_photo'"), nullable=False),
        sa.Column("trigger_event", sa.String(length=32), server_default=sa.text("'any'"), nullable=False),
        sa.Column("is_enabled", sa.Boolean(), server_default=sa.text("true"), nullable=False),
        sa.Column("created_at", sa.DateTime(timezone=True), server_default=sa.func.now(), nullable=False),
        sa.ForeignKeyConstraint(
            ["source_device_uuid"], ["devices.uuid"], name="fk_device_links_source_device_uuid_devices", ondelete="CASCADE"
        ),
        sa.ForeignKeyConstraint(
            ["target_device_uuid"], ["devices.uuid"], name="fk_device_links_target_device_uuid_devices", ondelete="CASCADE"
        ),
        sa.PrimaryKeyConstraint("id", name="pk_device_links"),
        sa.UniqueConstraint(
            "source_device_uuid", "target_device_uuid", "action", name="uq_device_links_source_target_action"
        ),
    )
    op.create_index("ix_device_links_source", "device_links", ["source_device_uuid"])
    op.create_index("ix_device_links_target", "device_links", ["target_device_uuid"])


def downgrade() -> None:
    op.drop_index("ix_device_links_target", table_name="device_links")
    op.drop_index("ix_device_links_source", table_name="device_links")
    op.drop_table("device_links")

    op.drop_index("ix_ir_commands_device_status", table_name="ir_commands")
    op.drop_table("ir_commands")

    op.drop_index("ix_leak_events_device_timestamp", table_name="leak_events")
    op.drop_table("leak_events")

    op.drop_index("ix_motion_photos_device_timestamp", table_name="motion_photos")
    op.drop_table("motion_photos")

    op.execute(
        sa.text(
            "DELETE FROM device_types WHERE name IN ('MotionCamera', 'IRController', 'WaterLeakSensor')"
        )
    )
