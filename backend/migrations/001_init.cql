-- Nexify ScyllaDB schema. One table per query; time-series tables use
-- Time-Window Compaction and a default TTL so partitions stay bounded.
-- Applied automatically by the API on start (store::migrate), or by hand:
--   cqlsh -f migrations/001_init.cql

CREATE KEYSPACE IF NOT EXISTS nexify
  WITH replication = {'class': 'NetworkTopologyStrategy', 'replication_factor': 1}
  -- Claiming a device uses lightweight transactions, which ScyllaDB 2025.x
  -- does not support on tablet keyspaces yet.
  AND tablets = {'enabled': false};

-- ---------- Organisations, sites, devices ------------------------------------
CREATE TABLE IF NOT EXISTS nexify.orgs (
  org_id text PRIMARY KEY,
  name text,
  api_token_hash text,          -- sha256 of the console's server token
  created_at timestamp
);

-- Console/API tokens. Only the sha256 is stored.
CREATE TABLE IF NOT EXISTS nexify.api_tokens (
  token_hash text PRIMARY KEY,
  org_id text,
  label text,
  created_at timestamp
);

CREATE TABLE IF NOT EXISTS nexify.sites_by_org (
  org_id text,
  site_id text,
  name text,
  city text,
  lat double,
  lon double,
  system_kw double,
  tariff_inr double,
  created_at timestamp,
  PRIMARY KEY (org_id, site_id)
);

CREATE TABLE IF NOT EXISTS nexify.sites (
  site_id text PRIMARY KEY,
  org_id text,
  name text,
  city text,
  lat double,
  lon double,
  system_kw double,
  tariff_inr double
);

CREATE TABLE IF NOT EXISTS nexify.devices (
  device_id text PRIMARY KEY,   -- "dock-" + MAC, set at flashing
  kind text,                    -- dock | box | node
  key_ver int,                  -- device key = HMAC(master, id:ver); bump to rotate
  org_id text,                  -- null until claimed
  site_id text,
  name text,
  fw text,
  registered_at timestamp,
  claimed_at timestamp,
  revoked boolean
);

CREATE TABLE IF NOT EXISTS nexify.devices_by_site (
  site_id text,
  device_id text,
  kind text,
  name text,
  PRIMARY KEY (site_id, device_id)
);

-- What is attached to a dock: its control box (ESP-NOW peer) and sensors.
-- Written from the dock's "inventory" event; read by the console.
CREATE TABLE IF NOT EXISTS nexify.attachments_by_dock (
  dock_id text,
  slot text,                    -- box | ina226 | ads1115 | ds18b20:0 | dust | robot ...
  kind text,
  serial text,                  -- MAC, ROM code or I2C address
  status text,                  -- ok | missing | fault
  first_seen timestamp,
  last_seen timestamp,
  PRIMARY KEY (dock_id, slot)
);

-- Latest state per device: one row, overwritten by the rollup worker.
CREATE TABLE IF NOT EXISTS nexify.device_state (
  device_id text PRIMARY KEY,
  last_seen timestamp,
  verdict text,
  confidence int,
  action text,
  robot text,
  pr double,
  loss_pct double,
  p double,
  pe double,
  kwh_today double,
  kwh_lost_today double,
  day date,
  sensors text                  -- JSON sensor inventory reported by the dock
);

-- Claim codes shown on the control box. Expire after 15 minutes.
CREATE TABLE IF NOT EXISTS nexify.pairing_codes (
  code text PRIMARY KEY,
  device_id text,
  created_at timestamp
) WITH default_time_to_live = 900;

-- ---------- Time series -----------------------------------------------------------------
CREATE TABLE IF NOT EXISTS nexify.readings_by_device_day (
  device_id text,
  day date,
  ts timestamp,
  v float, i float, p float, pe float, pr float, lo float,
  gc float, gt float, gs float, gcs float, el float,
  sr float, di float, tp float, ta float,
  vd text, cf int, ac text, rb text, ly int,
  PRIMARY KEY ((device_id, day), ts)
) WITH CLUSTERING ORDER BY (ts DESC)
  AND default_time_to_live = 15552000   -- 180 days of raw 10 s samples
  AND compaction = {'class': 'TimeWindowCompactionStrategy', 'compaction_window_unit': 'DAYS', 'compaction_window_size': 7};

CREATE TABLE IF NOT EXISTS nexify.rollup_15m_by_device_day (
  device_id text,
  day date,
  bucket timestamp,
  n int,
  p double, pe double, p_clear double,
  dust double, shade double, wiring double, unexplained double,
  PRIMARY KEY ((device_id, day), bucket)
) WITH default_time_to_live = 63072000
  AND compaction = {'class': 'TimeWindowCompactionStrategy', 'compaction_window_unit': 'DAYS', 'compaction_window_size': 30};

CREATE TABLE IF NOT EXISTS nexify.loss_hourly_by_device_month (
  device_id text,
  month text,                   -- "2026-12"
  hour timestamp,
  n int,
  loss_sum double,
  PRIMARY KEY ((device_id, month), hour)
) WITH default_time_to_live = 63072000;

CREATE TABLE IF NOT EXISTS nexify.sweeps_by_device_month (
  device_id text,
  month text,
  ts timestamp,
  g float, tc float, voc float, isc float, pmax float, vmp float, imp float,
  ff float, rs float, humps int, pexp float, ms int,
  v list<float>,
  i list<float>,
  PRIMARY KEY ((device_id, month), ts)
) WITH CLUSTERING ORDER BY (ts DESC)
  AND default_time_to_live = 63072000;

CREATE TABLE IF NOT EXISTS nexify.events_by_device_month (
  device_id text,
  month text,
  ts timestamp,
  event_id timeuuid,
  type text,
  data text,                    -- JSON
  PRIMARY KEY ((device_id, month), ts, event_id)
) WITH CLUSTERING ORDER BY (ts DESC, event_id DESC);

CREATE TABLE IF NOT EXISTS nexify.cases_by_site (
  site_id text,
  case_id timeuuid,
  device_id text,
  opened timestamp,
  cause text,
  title text,
  outcome text,                 -- open | resolved | revised
  steps text,                   -- JSON list of {t, text}
  PRIMARY KEY (site_id, case_id)
) WITH CLUSTERING ORDER BY (case_id DESC);
