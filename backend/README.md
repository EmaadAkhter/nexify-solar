# Backend: Rust API and event workers

One binary (`crates/api`) serves HTTP and runs three event workers. Devices write to NATS
JetStream through the API; workers turn that stream into tables in CockroachDB (Postgres wire
protocol, so any Postgres works for development too).

```
crates/domain    wire format (same JSON keys as the firmware), NATS subjects, HMAC auth,
                 claim codes, loss attribution. No I/O, unit-tested.
crates/store     CockroachDB via sqlx: idempotent UPSERTs, row-level TTL on time series.
crates/workers   writer, rollup, cases: durable JetStream consumers.
crates/api       axum HTTP API, auth, SSE. Starts the workers too (ROLE=all).
migrations/      SQL, applied on every start (IF NOT EXISTS).
scripts/         provision.py (flash-time), sim_dock.py (end-to-end test).
```

## Run it

```
cd backend
docker compose up -d          # CockroachDB, NATS, API on :8080
curl localhost:8080/v1/health
python3 scripts/sim_dock.py --provision-token change-me-provision-token --console-token change-me-console-token
```

`sim_dock.py` provisions a fake dock, gets a claim code, claims it into a new site, uploads six
hours of signed readings plus a dust case, checks that a replayed batch is dropped and a bad
signature is refused. Then `curl -H "authorization: Bearer change-me-console-token" localhost:8080/v1/sites`.

For development without Docker for the API: start `cockroach` and `nats` from the compose file, then
`DEVICE_MASTER_KEY=... PROVISION_TOKEN=... CONSOLE_TOKEN=... CONSOLE_ORG=nexify-demo MIGRATIONS_DIR=migrations cargo run -p api`.

## Deploy

CockroachDB Cloud + Fly.io (`fly.toml`, `Dockerfile.fly`: the API and a NATS server on one
machine) + Vercel for the website. Step by step: [../docs/deployment.md](../docs/deployment.md).

## Settings

| Variable | Meaning |
|---|---|
| `DATABASE_URL` | `postgresql://user:pass@host:26257/db?sslmode=verify-full` (local default: `postgresql://root@127.0.0.1:26257/nexify?sslmode=disable`) |
| `DB_POOL` | database connections, default 10 |
| `NATS_URL` | `nats://host:4222` (JetStream enabled) |
| `BIND` | listen address, default `0.0.0.0:8080` |
| `DEVICE_MASTER_KEY` | every device key is derived from it. Long, random, never changes. **Required** |
| `PROVISION_TOKEN` | bearer token for `POST /v1/provision` (factory/bench only). Unset = provisioning off |
| `CONSOLE_TOKEN`, `CONSOLE_ORG` | a console token for that org, created at start |
| `CONSOLE_URL` | the web console, for the claim-code QR link |
| `TZ_OFFSET_MIN` | site-local offset for "today" (India: 330) |
| `ROLE` | `all` (default), `api` or `workers`, to scale them apart |
| `DEMO_EMAIL`, `DEMO_PASSWORD` | a shared demo login that owns `CONSOLE_ORG` (the demo fleet); its password is reset on every start and can't be changed in the console |
| `SIMULATOR` | `on`: ten simulated docks stream the demo sites into `CONSOLE_ORG` (see below). `off` (default) also hides them |
| `SAMPLE_S` | seconds between simulated dock readings, default 10 (30 on Fly) |
| `ROLLUP_FLUSH_MS` | how often rollups are written, default 3000 (15000 on Fly) |
| `RESEND_API_KEY`, `ALERT_EMAIL_FROM` | email alerts through Resend (optional) |
| `TWILIO_ACCOUNT_SID`, `TWILIO_AUTH_TOKEN`, `TWILIO_SMS_FROM`, `TWILIO_WHATSAPP_FROM` | SMS and WhatsApp alerts through Twilio (optional) |
| `MQTT_URL`, `MQTT_CA_CERT`, `MQTT_CA_KEY` | MQTT over TLS for docks (optional; see `docs/deployment.md`). Also `MQTT_DEVICE_URL`, `MQTT_SERVER_CA`, `MQTT_USERNAME`, `MQTT_PASSWORD` |

## How data flows

1. `POST /v1/ingest` checks `x-sig = HMAC-SHA256(key, "<x-ts>.<body>")` (5-minute window; v1
   `x-device-key` still accepted), splits the batch and publishes each item to
   `telemetry.{reading,sweep,event}.<device>` with a `Nats-Msg-Id`, so a re-sent batch is
   dropped by JetStream. The request never waits on the database.
2. **writer** stores raw rows (`readings`, `sweeps`, `events`, and `attachments` from
   `inventory` events) and publishes
   `nexify.written.<device>`.
3. **rollup** batches those for a few seconds, re-reads each touched hour and rewrites its
   15-minute loss-river buckets, sun-clock cell and the device's latest state, then pushes
   `live.state.<device>` on core NATS for the SSE stream. Recomputing from raw rows makes
   redelivery harmless. Messages are acked only after the flush succeeds.
4. **cases** turns `verdict`, `clean_start`, `clean_done`, `clean_abort`, `recovery`, `service`
   and `robot_fault` events into case files per site. A step goes to the open case of its
   cause (a clean to the dust case, a repair to the wiring case). People's acknowledgements
   and notes live in their own columns, so the worker never overwrites them.
5. **simulator** (only with `SIMULATOR=on`) is ten virtual docks, `sim-<site>`, registered
   and claimed like real ones. Every 10 s it puts what each would upload on the same
   JetStream subjects `/v1/ingest` uses, so every number in the console, demo sites included,
   comes from the database. It models soiling at 0.37 %/day, robot cleans at dusk past 5 %, a
   staff-washed site, a wiring fault a technician fixes, afternoon shade, cloud and a site
   whose sunlight sources disagree. It backfills 14 days on first start and resumes from the
   device state after a restart. It also obeys Clean now / Stop.

### Commands: Clean now / Stop

`POST /v1/devices/{id}/commands {kind: "clean"|"stop"}` queues a command
(`commands_by_device`). The dock gets it in the reply to its next upload
(`{"commands":[{"id","kind"}]}`, status `sent`), acts, and reports a `command` event
(`{id, status: done|failed, result}`), which the writer records. A command nobody picked up
in 15 minutes expires. While the robot moves the dock does a short upload every 10 s, so Stop
arrives within about 10 s; otherwise within one upload interval (30 s).

Time-series tables use Time-Window Compaction with TTLs (raw readings 180 days, rollups 2 years).
Claiming uses a lightweight transaction (Paxos), so two people typing the same code cannot both win.

## API

| Method and path | Who | What |
|---|---|---|
| `GET /v1/health` | anyone | database and NATS reachable |
| `POST /v1/provision` | bench, `PROVISION_TOKEN` | register a device, returns its key once |
| `POST /v1/ingest` | device, signed | upload batch |
| `POST /v1/device/claim-code` | device, signed | 8-character code for the console, 15 min |
| `POST /v1/device/whoami` | device, signed | claimed yet? which site? |
| `GET /v1/claim/{code}` | console token | which device a code belongs to |
| `POST /v1/claim` | console token | `{code, siteId}` or `{code, site:{name,city,systemKw,tariffInr}}` |
| `GET /v1/sites`, `POST /v1/sites` | console token | fleet summaries, create a site |
| `GET /v1/sites/{id}?day=YYYY-MM-DD` | console token | everything the site page needs (same shape as `web/src/lib/types.ts`), for today or any of the last 180 days |
| `PATCH /v1/sites/{id}` | console token | `{name, city, lat, lon, systemKw, tariffInr}`, any subset |
| `POST /v1/sites/{id}/cases/{case}/ack` | console token | `{by}`: someone has seen the case |
| `POST /v1/sites/{id}/cases/{case}/notes` | console token | `{text, by}`: append a note |
| `GET /v1/devices/{id}` | console token | device, state, attachments, recent events |
| `PATCH /v1/devices/{id}` | console token | `{name}` |
| `DELETE /v1/devices/{id}` | console token | take it off the site and org; data stays; it can be claimed again |
| `GET`, `POST /v1/devices/{id}/commands` | console token | recent commands; queue `{kind: clean\|stop, by}` |
| `POST /v1/devices/{id}/commands/{cmd}/cancel` | console token | cancel one the dock has not picked up |
| `POST /v1/device/mqtt` | device, signed | `{csr}`: this dock's MQTT certificate, broker URL and topics |
| `GET /v1/device/firmware/{version}` | device, signed | download a firmware image (OTA) |
| `GET /v1/firmware` | console token | firmware builds, rollouts, each dock's version |
| `POST /v1/firmware/{kind}/{version}` | bench, `PROVISION_TOKEN` | upload a build (`scripts/release_fw.py`) |
| `POST`, `DELETE /v1/devices/{id}/firmware` | admin | start `{version}` / cancel an update |
| `GET`, `PATCH /v1/org/alerts` | viewer / admin | who gets alerts on which channel, recent deliveries |
| `POST /v1/org/alerts/test` | admin | send a test alert now |
| `GET /v1/stream` | console token | Server-Sent Events: a `site` event with the site's fresh summary whenever one of its devices reports |

## Pairing, end to end

```
bench:   provision.py ──POST /v1/provision──▶ key ──serial──▶ dock NVS   (key never sent again)
on site: box ⇄ dock     X25519 over ESP-NOW, 4-digit check code, encrypted link from then on
         box "Add to web" ▶ dock ──signed POST /v1/device/claim-code──▶ code + QR on the box
console: /console/add?code=… ──POST /v1/claim──▶ device bound to org + site (conditional UPDATE: one winner)
```

## Tests

```
cargo test                                          # unit tests (domain, store, workers)
NEXIFY_TEST_DATABASE_URL=postgresql://root@127.0.0.1:26257/nexify?sslmode=disable \
  cargo test -p store --test live                   # against a real CockroachDB
python3 scripts/sim_dock.py                         # whole pipeline against a running stack:
                                                    # pairing, ingest, edits, Clean now, notes, OTA, removal
python3 scripts/sim_dock.py --mock-port 9099        # plus alerts, with a fake Resend/Twilio on :9099
                                                    # (start the API with RESEND_API_URL/TWILIO_API_URL there)
python3 scripts/mqtt_e2e.py --broker localhost:8883 # MQTT over TLS through a real broker
```
