-- Over-the-air firmware updates. Written to run on CockroachDB and plain
-- Postgres alike (TEXT, BYTEA, separate CREATE INDEX).

-- One row per uploaded build. kind: dock | box.
CREATE TABLE IF NOT EXISTS firmware_releases (
  kind TEXT NOT NULL,
  version TEXT NOT NULL,
  size INT8 NOT NULL,
  sha256 TEXT NOT NULL,          -- hex, of the whole image
  notes TEXT,
  uploaded_by TEXT,
  created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  PRIMARY KEY (kind, version)
);

-- The image itself, in 64 KiB pieces (keeps every row small).
CREATE TABLE IF NOT EXISTS firmware_chunks (
  kind TEXT NOT NULL,
  version TEXT NOT NULL,
  idx INT4 NOT NULL,
  data BYTEA NOT NULL,
  PRIMARY KEY (kind, version, idx)
);

-- What each device should run. status: pending | downloading | installed |
-- done | failed | rolled_back | cancelled.
CREATE TABLE IF NOT EXISTS firmware_rollouts (
  device_id TEXT PRIMARY KEY,
  version TEXT NOT NULL,
  from_version TEXT,
  status TEXT NOT NULL,
  detail TEXT,
  requested_by TEXT,
  attempts INT4 NOT NULL DEFAULT 0,
  created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  updated_at TIMESTAMPTZ NOT NULL DEFAULT now()
);
