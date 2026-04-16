"""Drop legacy device sessions table if it still exists."""

from __future__ import annotations

from alembic import op
import sqlalchemy as sa

# revision identifiers, used by Alembic.
revision = "20260417_0005"
down_revision = "20260417_0004"
branch_labels = None
depends_on = None


def upgrade() -> None:
    op.execute(sa.text("DROP TABLE IF EXISTS device_sessions CASCADE"))


def downgrade() -> None:
    # The legacy table schema is not part of the current backend model,
    # so this migration intentionally does not recreate it.
    pass
