"""Rename sensor_data to airsensor_data and add co2 telemetry."""

from __future__ import annotations

from alembic import op
import sqlalchemy as sa

# revision identifiers, used by Alembic.
revision = "20260424_0006"
down_revision = "20260417_0005"
branch_labels = None
depends_on = None


def upgrade() -> None:
    op.rename_table("sensor_data", "airsensor_data")
    op.execute(sa.text("ALTER INDEX IF EXISTS ix_sensor_data_device_timestamp RENAME TO ix_airsensor_data_device_timestamp"))
    op.add_column("airsensor_data", sa.Column("co2_ppm", sa.Integer(), nullable=True))


def downgrade() -> None:
    op.drop_column("airsensor_data", "co2_ppm")
    op.execute(sa.text("ALTER INDEX IF EXISTS ix_airsensor_data_device_timestamp RENAME TO ix_sensor_data_device_timestamp"))
    op.rename_table("airsensor_data", "sensor_data")
