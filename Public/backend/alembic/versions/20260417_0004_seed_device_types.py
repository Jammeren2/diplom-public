"""Seed default device types."""

from __future__ import annotations

from alembic import op
import sqlalchemy as sa

# revision identifiers, used by Alembic.
revision = "20260417_0004"
down_revision = "20260417_0002"
branch_labels = None
depends_on = None


def upgrade() -> None:
    op.execute(
        sa.text(
            """
            INSERT INTO device_types (name, description)
            VALUES
                ('ImpactDetector', 'Impact detector device'),
                ('AirQualityStation', 'Air quality station device')
            ON CONFLICT (name) DO NOTHING
            """
        )
    )


def downgrade() -> None:
    pass
