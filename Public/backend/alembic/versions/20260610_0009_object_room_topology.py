"""Add object / room / device-placement topology.

Lets users group devices into objects (sites) → rooms → pinned positions on a
room's floor plan, so alerts can report where and which device triggered.
"""

from __future__ import annotations

from alembic import op
import sqlalchemy as sa
from sqlalchemy.dialects import postgresql

# revision identifiers, used by Alembic.
revision = "20260610_0009"
down_revision = "20260531_0008"
branch_labels = None
depends_on = None


def upgrade() -> None:
    op.create_table(
        "site_objects",
        sa.Column("uuid", postgresql.UUID(as_uuid=True), nullable=False),
        sa.Column("owner_user_uuid", postgresql.UUID(as_uuid=True), nullable=False),
        sa.Column("name", sa.String(length=128), nullable=False),
        sa.Column("description", sa.Text(), nullable=True),
        sa.Column("created_at", sa.DateTime(timezone=True), server_default=sa.func.now(), nullable=False),
        sa.ForeignKeyConstraint(
            ["owner_user_uuid"], ["users.uuid"], name="fk_site_objects_owner_user_uuid_users", ondelete="CASCADE"
        ),
        sa.PrimaryKeyConstraint("uuid", name="pk_site_objects"),
    )
    op.create_index("ix_site_objects_owner_user_uuid", "site_objects", ["owner_user_uuid"])

    op.create_table(
        "rooms",
        sa.Column("uuid", postgresql.UUID(as_uuid=True), nullable=False),
        sa.Column("object_uuid", postgresql.UUID(as_uuid=True), nullable=False),
        sa.Column("name", sa.String(length=128), nullable=False),
        sa.Column("plan_image_path", sa.String(length=512), nullable=True),
        sa.Column("plan_mime_type", sa.String(length=100), nullable=True),
        sa.Column("created_at", sa.DateTime(timezone=True), server_default=sa.func.now(), nullable=False),
        sa.ForeignKeyConstraint(
            ["object_uuid"], ["site_objects.uuid"], name="fk_rooms_object_uuid_site_objects", ondelete="CASCADE"
        ),
        sa.PrimaryKeyConstraint("uuid", name="pk_rooms"),
    )
    op.create_index("ix_rooms_object_uuid", "rooms", ["object_uuid"])

    op.create_table(
        "device_placements",
        sa.Column("uuid", postgresql.UUID(as_uuid=True), nullable=False),
        sa.Column("room_uuid", postgresql.UUID(as_uuid=True), nullable=False),
        sa.Column("device_uuid", postgresql.UUID(as_uuid=True), nullable=False),
        sa.Column("pos_x", sa.Numeric(precision=7, scale=5), nullable=False),
        sa.Column("pos_y", sa.Numeric(precision=7, scale=5), nullable=False),
        sa.Column("label", sa.String(length=128), nullable=True),
        sa.Column("created_at", sa.DateTime(timezone=True), server_default=sa.func.now(), nullable=False),
        sa.ForeignKeyConstraint(
            ["room_uuid"], ["rooms.uuid"], name="fk_device_placements_room_uuid_rooms", ondelete="CASCADE"
        ),
        sa.ForeignKeyConstraint(
            ["device_uuid"], ["devices.uuid"], name="fk_device_placements_device_uuid_devices", ondelete="CASCADE"
        ),
        sa.PrimaryKeyConstraint("uuid", name="pk_device_placements"),
        sa.UniqueConstraint("device_uuid", name="uq_device_placements_device"),
    )
    op.create_index("ix_device_placements_room_uuid", "device_placements", ["room_uuid"])
    op.create_index("ix_device_placements_device_uuid", "device_placements", ["device_uuid"])


def downgrade() -> None:
    op.drop_index("ix_device_placements_device_uuid", table_name="device_placements")
    op.drop_index("ix_device_placements_room_uuid", table_name="device_placements")
    op.drop_table("device_placements")

    op.drop_index("ix_rooms_object_uuid", table_name="rooms")
    op.drop_table("rooms")

    op.drop_index("ix_site_objects_owner_user_uuid", table_name="site_objects")
    op.drop_table("site_objects")
