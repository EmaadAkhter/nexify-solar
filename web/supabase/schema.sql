-- Nexify Solar — database schema (Supabase / Postgres).
-- Run once in the Supabase SQL editor. The web app talks to these tables only
-- from the server, with the service-role key, so row-level security stays on
-- with no public policies: nothing here is readable from a browser.

create table if not exists sites (
  id          text primary key,
  name        text not null,
  city        text,
  system_kw   real,               -- installed size
  installer   text,
  tariff_inr  real default 7,     -- ₹ per kWh for the money figures
  created_at  timestamptz default now()
);

create table if not exists devices (
  id          text primary key,   -- matches CLOUD_DEVICE_ID in the firmware
  site_id     text references sites(id) on delete cascade,
  name        text,
  key_hash    text not null,      -- sha256 hex of CLOUD_DEVICE_KEY
  panel_wp    real,               -- rated watts of the monitored panel/string
  last_seen   timestamptz,
  fw          text,
  created_at  timestamptz default now()
);

-- One row every 10 s from the dock (about 4,000 rows per daylight day).
create table if not exists readings (
  device_id   text references devices(id) on delete cascade,
  t           timestamptz not null,
  v real, i real, p real,         -- panel volts, amps, watts
  pe real,                        -- expected watts
  pr real, lo real,               -- performance ratio, % loss
  gc real, gt real, gs real, gcs real,   -- W/m²: clean cell, twin cell, sky data, clear-sky model
  el real,                        -- sun elevation, degrees
  sr real, di real,               -- soiling ratio, dust index %
  tp real, ta real,               -- panel and air °C
  vd text, cf smallint,           -- verdict, confidence %
  ac text, rb text,               -- action, robot state
  ly smallint,                    -- reference layers working (bitmask)
  primary key (device_id, t)
);
create index if not exists readings_t on readings (device_id, t desc);

create table if not exists sweeps (
  id bigserial primary key,
  device_id text references devices(id) on delete cascade,
  t timestamptz not null,
  g real, tc real, voc real, isc real, pmax real, vmp real, imp real,
  ff real, rs real, humps smallint, pexp real, ms integer,
  v real[], i real[]
);
create index if not exists sweeps_t on sweeps (device_id, t desc);

create table if not exists events (
  id bigserial primary key,
  device_id text references devices(id) on delete cascade,
  t timestamptz not null,
  type text not null,             -- boot, verdict, clean_start, clean_done, recovery, robot_fault
  data jsonb
);
create index if not exists events_t on events (device_id, t desc);

create table if not exists pilot_requests (
  id bigserial primary key,
  created_at timestamptz default now(),
  name text, company text, email text, phone text,
  role text, sites integer, message text
);

alter table sites enable row level security;
alter table devices enable row level security;
alter table readings enable row level security;
alter table sweeps enable row level security;
alter table events enable row level security;
alter table pilot_requests enable row level security;

-- The prototype rig. Device key: replace 'change-me' with your own and put the
-- same text in firmware/dock/include/secrets.h.
insert into sites (id, name, city, system_kw, installer)
values ('rizvi-rig', 'Rizvi College test rig', 'Mumbai', 0.025, 'Team Nexify')
on conflict (id) do nothing;
insert into devices (id, site_id, name, key_hash, panel_wp)
values ('dock-01', 'rizvi-rig', 'Dock 1', encode(sha256('change-me'::bytea), 'hex'), 21)
on conflict (id) do nothing;

-- 15-minute buckets for the loss river. The gap between expected and actual
-- power is put on the cause the dock named at that moment.
create or replace function river_buckets(dev text, t0 timestamptz, t1 timestamptz)
returns table (bt timestamptz, bp real, bpe real, bgc real, bgcs real,
               bdust real, bshade real, bwiring real, bunexplained real)
language sql stable as $$
  select to_timestamp(floor(extract(epoch from r.t) / 900) * 900),
         avg(r.p)::real, avg(r.pe)::real, avg(r.gc)::real, avg(r.gcs)::real,
         avg(case when r.vd = 'dust'   then greatest(r.pe - r.p, 0) else 0 end)::real,
         avg(case when r.vd = 'shade'  then greatest(r.pe - r.p, 0) else 0 end)::real,
         avg(case when r.vd = 'wiring' then greatest(r.pe - r.p, 0) else 0 end)::real,
         avg(case when r.vd not in ('dust', 'shade', 'wiring') and r.pe - r.p > 0.03 * r.pe
                  then r.pe - r.p else 0 end)::real
  from readings r
  where r.device_id = dev and r.t >= t0 and r.t < t1
  group by 1 order by 1
$$;

-- Hourly average loss (%) for the sun clock, in India time.
create or replace function hourly_loss(dev text, t0 timestamptz)
returns table (day date, hr int, loss real)
language sql stable as $$
  select (r.t at time zone 'Asia/Kolkata')::date,
         extract(hour from r.t at time zone 'Asia/Kolkata')::int,
         avg(r.lo)::real
  from readings r
  where r.device_id = dev and r.t >= t0 and r.pr is not null
  group by 1, 2 order by 1, 2
$$;
