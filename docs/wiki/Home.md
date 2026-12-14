# Nexify Solar

**Find out why a rooftop solar panel is making less, and clean it only when it's dust.**

Team Nexify · Rizvi College of Engineering, Mumbai · Vishwakarma Awards 2026–27, IIT Hyderabad,
Sustainable Energy track · Application VK26-IITH-SE-0109

Website and live console: https://nexify-solar.vercel.app

## What it is

A retrofit kit for rooftop solar with three parts:

1. **The dock.** It sits at the end of the panel row. It measures the panel and compares it with
   four references: a clean reference cell, a "twin" cell that gets dusty like the panel, an
   optical dust sensor, and sky data. Every 15 minutes it also traces the panel's I-V curve.
2. **A cleaning robot on rails.** It brushes the panel dry first and sprays only if dust sticks.
   It cleans at dawn or dusk and parks in the dock.
3. **An indoor control box.** A screen with two buttons that shows the verdict (dust, shade, wiring fault
   or cloud) and what to do, with **Clean now** and **Stop** buttons.

A **web console** shows a whole fleet of sites live, sends alerts (email, SMS, WhatsApp) and
updates the dock firmware over the air.

## Pages

| Page | What's in it |
|---|---|
| [[How it works]] | Sensors, the decision rules, when and how it cleans |
| [[Night safety and the clock]] | Why it never cleans at night, where the time comes from, and dusk detection with no clock |
| [[Hardware]] | Bench rig parts, ESP32 pins, I²C addresses, the CAD design |
| [[Firmware]] | Both boards, the console commands, demo mode, versions |
| [[Flashing and bring-up]] | Upload the firmware, connect, pair, calibrate |
| [[Cloud and console]] | Rust backend, web console, alerts, deployment |
| [[Troubleshooting]] | Common problems and fixes |
| [[Development and CI]] | Repo layout, running it locally, checks on every pull request |

## Status (December 2026)

| | |
|---|---|
| Stage 2 submission | Done |
| Firmware, backend, web console | Built, tested on the PC and in CI, deployed |
| Dock firmware | 0.8.0 |
| Bench prototype | Being assembled: the firmware hasn't run on the real boards yet |
| Next | Calibrate on the rig, measure the targets (5% alert, under 2 minutes to flag wiring) |

## Team

- Touheed Shaikh: team leader, hardware development
- Emaad Ansari: software and embedded systems
- Abdul Ghani: research and brainstorming

Faculty mentors: Prof. Ramkumar Maurya and Prof. Vijay Shanker.

The code, CAD and documents are in the [repository](https://github.com/EmaadAkhter/nexify-solar/tree/main). Its [README](https://github.com/EmaadAkhter/nexify-solar/blob/main/README.md) is the
short version of this wiki.
