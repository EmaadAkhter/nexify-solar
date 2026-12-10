# Nexify Solar

Team Nexify (Rizvi College of Engineering) · Vishwakarma Awards 2026–27, IIT Hyderabad,
Sustainable Energy track · Application VK26-IITH-SE-0109.

A retrofit system that works out **why** a rooftop solar panel lost output (dust, shade,
wiring or just cloud) and sends a rail-mounted robot to clean it when dust is the cause.

| Folder | What |
|---|---|
| `firmware/dock` | ESP32 #1: sensing, I–V tracer, decision engine, robot, cloud upload |
| `firmware/controlbox` | ESP32 #2: indoor touch screen |
| `firmware/common` | Radio messages and pairing/signing crypto shared by both boards |
| `backend` | Rust API and event workers on CockroachDB and NATS JetStream |
| `web` | B2B website and live console (Next.js) |

```
dock ──signed HTTPS──▶ backend /v1/ingest ──▶ NATS JetStream ──▶ writer ▶ CockroachDB
  ▲  ESP-NOW (paired,                                         ├▶ rollup ▶ river, sun clock, state ─▶ SSE ─▶ web console
  │  encrypted)                                               └▶ cases  ▶ case files per site
control box (touch screen, claim code + QR) ───────────────────────────────────▶ /console/add
```

To put the firmware on the ESP32 boards, follow [firmware/UPLOADING.md](firmware/UPLOADING.md).
Start with [firmware/README.md](firmware/README.md), then [backend/README.md](backend/README.md)
and [web/README.md](web/README.md). Hosting (CockroachDB Cloud, Fly.io, Vercel, all free tiers):
[DEPLOY.md](DEPLOY.md).
