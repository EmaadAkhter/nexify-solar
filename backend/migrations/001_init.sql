-- Nexify schema for CockroachDB (Postgres wire protocol). Applied by the API
-- on start (store::migrate), statement by statement; every statement is
-- idempotent, so it runs on every boot.
--
-- Time series use CockroachDB row-level TTL, so old rows delete themselves:
-- raw readings and sweeps 180 days, events 1 year, rollups 2 years.

-- ---------- Organisations, sites, devices ------------------------------------
CREATE TABLE IF NOT EXISTS orgs (
  org_id STRING PRIMARY KEY,
  name STRING,
  created_at TIMESTAMPTZ NOT NULL DEFAULT now()
);

-- Console/API tokens. Only the sha256 is stored.
CREATE TABLE IF NOT EXISTS api_tokens (
  token_hash STRING PRIMARY KEY,
  org_id STRING NOT NULL,
  label STRING,
  created_at TIMESTAMPTZ NOT NULL DEFAULT now()
);

CREATE TABLE IF NOT EXISTS sites (
  site_id STRING PRIMARY KEY,
  org_id STRING,
  name STRING,
  city STRING,
  lat FLOAT8,
  lon FLOAT8,
  system_kw FLOAT8,
  tariff_inr FLOAT8,
  demo BOOL,                     -- made by the simulator (SIMULATOR=on)
  created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  INDEX sites_by_org (org_id)
);

CREATE TABLE IF NOT EXISTS devices (
  device_id STRING PRIMARY KEY,  -- "dock-" + MAC, set at flashing
  kind STRING,                   -- dock | box | node
  key_ver INT4,                  -- device key = HMAC(master, id:ver); bump to rotate
  org_id STRING,                 -- null until claimed
  site_id STRING,
  name STRING,
  fw STRING,
  registered_at TIMESTAMPTZ,
  claimed_at TIMESTAMPTZ,
  revoked BOOL,
  INDEX devices_by_site (site_id)
);

-- What is attached to a dock: its control box (ESP-NOW peer) and sensors.
CREATE TABLE IF NOT EXISTS attachments (
  dock_id STRING,
  slot STRING,                   -- box | ina226 | ads1115 | ds18b20:0 | ...
  kind STRING,
  serial STRING,
  status STRING,                 -- ok | missing | fault
  first_seen TIMESTAMPTZ,
  last_seen TIMESTAMPTZ,
  PRIMARY KEY (dock_id, slot)
);

-- Claim codes, valid 15 minutes (checked on read; old rows are swept on insert).
CREATE TABLE IF NOT EXISTS pairing_codes (
  code STRING PRIMARY KEY,
  device_id STRING NOT NULL,
  created_at TIMESTAMPTZ NOT NULL DEFAULT now()
);

-- ---------- Telemetry ---------------------------------------------------------
CREATE TABLE IF NOT EXISTS readings (
  device_id STRING,
  ts TIMESTAMPTZ,
  v FLOAT4, i FLOAT4, p FLOAT4, pe FLOAT4, pr FLOAT4, lo FLOAT4,
  gc FLOAT4, gt FLOAT4, gs FLOAT4, gcs FLOAT4, el FLOAT4, sr FLOAT4, di FLOAT4,
  tp FLOAT4, ta FLOAT4,
  vd STRING, cf INT4, ac STRING, rb STRING, ly INT4,
  PRIMARY KEY (device_id, ts)
) WITH (ttl_expire_after = '180 days', ttl_job_cron = '@daily');

CREATE TABLE IF NOT EXISTS sweeps (
  device_id STRING,
  ts TIMESTAMPTZ,
  g FLOAT4, tc FLOAT4, voc FLOAT4, isc FLOAT4, pmax FLOAT4, vmp FLOAT4, imp FLOAT4,
  ff FLOAT4, rs FLOAT4, humps INT4, pexp FLOAT4, ms INT4,
  v FLOAT4[], i FLOAT4[],
  PRIMARY KEY (device_id, ts)
) WITH (ttl_expire_after = '180 days', ttl_job_cron = '@daily');

CREATE TABLE IF NOT EXISTS events (
  device_id STRING,
  ts TIMESTAMPTZ,
  event_id UUID,                 -- derived from the event: re-delivery is idempotent
  type STRING,
  data STRING,                   -- JSON text, as the dock sent it
  PRIMARY KEY (device_id, ts, event_id)
) WITH (ttl_expire_after = '365 days', ttl_job_cron = '@daily');

-- 15-minute loss-river buckets, rebuilt from raw readings by the rollup worker.
CREATE TABLE IF NOT EXISTS rollups (
  device_id STRING,
  bucket TIMESTAMPTZ,
  n INT4 NOT NULL,
  p FLOAT8 NOT NULL, pe FLOAT8 NOT NULL, p_clear FLOAT8 NOT NULL,
  dust FLOAT8 NOT NULL, shade FLOAT8 NOT NULL, wiring FLOAT8 NOT NULL, unexplained FLOAT8 NOT NULL,
  loss_sum FLOAT8 NOT NULL DEFAULT 0, loss_n INT4 NOT NULL DEFAULT 0,
  PRIMARY KEY (device_id, bucket)
) WITH (ttl_expire_after = '730 days', ttl_job_cron = '@daily');

-- Sun clock: mean loss % per hour.
CREATE TABLE IF NOT EXISTS loss_hourly (
  device_id STRING,
  hour TIMESTAMPTZ,
  n INT4 NOT NULL,
  loss_sum FLOAT8 NOT NULL,
  PRIMARY KEY (device_id, hour)
) WITH (ttl_expire_after = '730 days', ttl_job_cron = '@daily');

-- Latest state per device (the fleet view reads only this).
CREATE TABLE IF NOT EXISTS device_state (
  device_id STRING PRIMARY KEY,
  last_seen TIMESTAMPTZ,
  verdict STRING, confidence INT4, action STRING, robot STRING,
  pr FLOAT8, loss_pct FLOAT8, p FLOAT8, pe FLOAT8,
  kwh_today FLOAT8, kwh_lost_today FLOAT8,
  day DATE,
  sensors STRING
);

-- ---------- Cases and commands ----------------------------------------------
-- Machine-made columns are written by the cases worker; acked_* and notes by
-- people in the console, and the worker never touches them.
CREATE TABLE IF NOT EXISTS cases (
  site_id STRING,
  case_id UUID,
  device_id STRING,
  opened TIMESTAMPTZ,
  cause STRING,
  title STRING,
  outcome STRING,                -- open | resolved | revised
  steps STRING,                  -- JSON [{t, text}]
  acked_at TIMESTAMPTZ,
  acked_by STRING,
  notes STRING[] NOT NULL DEFAULT ARRAY[]:::STRING[],   -- JSON {"t","by","text"} each
  PRIMARY KEY (site_id, case_id),
  INDEX cases_by_opened (site_id, opened DESC)
);

-- Console → dock commands ("clean", "stop"), delivered in the upload reply.
CREATE TABLE IF NOT EXISTS commands (
  device_id STRING,
  cmd_id UUID,
  kind STRING,                   -- clean | stop
  status STRING,                 -- queued | sent | done | failed | expired | cancelled
  created_at TIMESTAMPTZ,
  created_by STRING,
  sent_at TIMESTAMPTZ,
  done_at TIMESTAMPTZ,
  result STRING,
  PRIMARY KEY (device_id, cmd_id),
  INDEX commands_recent (device_id, created_at DESC)
) WITH (ttl_expire_after = '30 days', ttl_job_cron = '@daily');
