# Cloud and console

```
dock ──signed HTTPS (or MQTT/TLS)──▶ Rust API ──▶ NATS JetStream ──▶ workers ──▶ CockroachDB
                                         │                               │
                                         └──── live stream (SSE) ◀───────┘──▶ web console (Next.js)
```

| Part | Built with | Hosted on |
|---|---|---|
| API and workers | Rust (axum, sqlx, async-nats) | Render: https://nexify-api-89ny.onrender.com |
| Database | CockroachDB (Postgres wire protocol) | CockroachDB Cloud |
| Website and console | Next.js, React, D3, three.js | Vercel: https://nexify-solar.vercel.app |
| Alerts | Resend (email), Twilio (SMS, WhatsApp) | |

## How a reading gets to the console

1. The dock uploads a batch every 30 s. Every 10 s while the robot moves, so a Stop arrives
   quickly. Each batch is signed with HMAC-SHA256 using the dock's own key. A re-sent batch is
   dropped, and a bad signature is refused.
2. **writer** stores the raw readings, I-V sweeps and events.
3. **rollup** turns them into the loss chart, the sun clock and each device's live state, and
   pushes that state to open consoles.
4. **cases** turns verdicts, cleans and recoveries into **case files** per site. A case file
   records what was seen, what was done, and whether it worked.

With no internet, the dock queues readings on its flash (LittleFS) and sends them later.

## The web console

- **Fleet:** every site ranked by rupees lost per day, with the cause and the next step. You
  can search, filter by cause and sort.
- **Site page:**
  - the verdict, the evidence for it, the loss chart, the I-V fingerprint and the sun clock;
  - case files, the robot and the attached hardware;
  - any of the last 180 days.
  Operators can send **Clean now** or **Stop**.
- **Add device:** scan the QR code from the control box, or type its claim code.
- **Accounts:** sign up, then work in an organisation. The roles are viewer, operator, admin
  and owner.
- **Alerts:** email, SMS or WhatsApp for anything that needs a person: wiring, new shade, a
  faulty reference cell, a stopped robot, or a clean that didn't help. Dust never needs a
  person, so it never sends an alert.
- **Firmware:** release a build with `release_fw.py`, then update one dock or all.
- **Demo fleet:** ten simulated docks go through the same pipeline as real ones, labelled as
  simulated.

## Run it locally

```
cd backend && docker compose up -d                  # CockroachDB, NATS, API on :8080
cd web && npm install && npm run dev                # http://localhost:3000
```

With no settings, the website runs on a simulated fleet, so it needs no backend.

## More

- Backend settings, API routes and data flow: [backend/README.md](https://github.com/EmaadAkhter/nexify-solar/blob/main/backend/README.md)
- Website and console: [web/README.md](https://github.com/EmaadAkhter/nexify-solar/blob/main/web/README.md)
- Deploying on free tiers (database, API, website, alerts, OTA, MQTT): [docs/deployment.md](https://github.com/EmaadAkhter/nexify-solar/blob/main/docs/deployment.md)

Keys and tokens live only in the Render and Vercel settings. They are never in the repository
or this wiki.
