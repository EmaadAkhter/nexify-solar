# Nexify Solar

Team Nexify (Rizvi College of Engineering) · Vishwakarma Awards 2026–27, IIT Hyderabad,
Sustainable Energy track · Application VK26-IITH-SE-0109.

A retrofit system that works out **why** a rooftop solar panel lost output (dust, shade,
wiring or just cloud) and sends a rail-mounted robot to clean it when dust is the cause.

| Folder | What |
|---|---|
| `firmware/dock` | ESP32 #1: sensing, I–V tracer, decision engine, robot, cloud upload |
| `firmware/controlbox` | ESP32 #2: indoor touch screen |
| `firmware/common` | Radio messages shared by both boards |
| `web` | B2B website and live dashboard (in progress) |

Start with [firmware/README.md](firmware/README.md).
