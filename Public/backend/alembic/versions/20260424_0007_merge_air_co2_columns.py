"""Merge airsensor co2 columns into a single CO2_ppm column."""

from __future__ import annotations

from alembic import op
import sqlalchemy as sa

# revision identifiers, used by Alembic.
revision = "20260424_0007"
down_revision = "20260424_0006"
branch_labels = None
depends_on = None


def upgrade() -> None:
    op.execute(sa.text('UPDATE airsensor_data SET gas_level = COALESCE("co2_ppm"::numeric, gas_level) WHERE "co2_ppm" IS NOT NULL'))
    op.alter_column(
        "airsensor_data",
        "gas_level",
        existing_type=sa.Numeric(precision=8, scale=2),
        type_=sa.Integer(),
        postgresql_using="ROUND(gas_level)::integer",
        existing_nullable=True,
    )
    op.alter_column("airsensor_data", "gas_level", new_column_name="CO2_ppm", existing_type=sa.Integer(), existing_nullable=True)
    op.drop_column("airsensor_data", "co2_ppm")


def downgrade() -> None:
    op.add_column("airsensor_data", sa.Column("co2_ppm", sa.Integer(), nullable=True))
    op.execute(sa.text('UPDATE airsensor_data SET "co2_ppm" = "CO2_ppm"'))
    op.alter_column("airsensor_data", "CO2_ppm", new_column_name="gas_level", existing_type=sa.Integer(), existing_nullable=True)
    op.alter_column(
        "airsensor_data",
        "gas_level",
        existing_type=sa.Integer(),
        type_=sa.Numeric(precision=8, scale=2),
        postgresql_using="gas_level::numeric",
        existing_nullable=True,
    )
