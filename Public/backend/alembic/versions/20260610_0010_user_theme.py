"""Add a per-user dashboard theme preference.

Stores the chosen colour theme so it follows the user across sessions/devices.
"""

from __future__ import annotations

from alembic import op
import sqlalchemy as sa

# revision identifiers, used by Alembic.
revision = "20260610_0010"
down_revision = "20260610_0009"
branch_labels = None
depends_on = None


def upgrade() -> None:
    op.add_column(
        "users",
        sa.Column("theme", sa.String(length=16), server_default="dark", nullable=False),
    )


def downgrade() -> None:
    op.drop_column("users", "theme")
