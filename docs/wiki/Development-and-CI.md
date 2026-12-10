# Development and CI

## Repository layout

```
nexify-solar/
├── firmware/            ESP32 firmware (PlatformIO): dock, controlbox, common, arduino-sketches
├── backend/             Rust API and event workers
├── web/                 Website and live console (Next.js)
├── hardware/            CAD, schematic, FEA and mass reports, renders, videos, bench photos
├── docs/                Stage 2 submission, wiring diagrams, purchase list, deployment guide
├── .github/workflows/   CI
└── render.yaml          Render blueprint for the backend
```

## Working on it

- Branch from `main`, open a pull request, and fill in the template: what and why, how it
  was checked, and whether it was tested on hardware.
- Never commit keys or tokens (`secrets.h`, `.env`). Hosting secrets live in Render and Vercel.

## What CI checks on every pull request

[ci.yml](https://github.com/EmaadAkhter/nexify-solar/blob/main/.github/workflows/ci.yml) runs only the jobs for the parts a change touches:

| Job | Checks |
|---|---|
| Backend (Rust) | `cargo fmt`, `clippy` with warnings as errors, all tests against a real CockroachDB |
| Website and console | Type check and a production build |
| Firmware (ESP32) | Host tests of the core logic, the robot simulation, the crypto test vectors, PlatformIO builds of both boards, and the whole-device simulation (the real dock firmware on simulated hardware, sun, dust and network). The `.bin` files are kept as artifacts |
| Python scripts | Compile check |
| **CI passed** | Sums them up |

The firmware job runs on Ubuntu 24.04 on purpose. It has mbedTLS 2.28, the same major version
as the ESP32 toolchain, which the crypto tests need.

**To block merging until CI is green:**
1. Go to Settings → Rules → Rulesets.
2. Target `main`.
3. Choose *Require status checks to pass* and pick **CI passed**.

On a private repo this needs GitHub Pro, which is free with the GitHub Student Developer Pack.

## Deploys

- **Website:** merging to `main` redeploys it on Vercel. Every pull request also gets a
  preview link.
- **API:** merging to `main` redeploys it on Render.
- **Dock firmware:** goes out over the air (see [[Firmware]]). The control box is flashed over USB.

## About this wiki

The wiki pages live in the repository, in [docs/wiki](https://github.com/EmaadAkhter/nexify-solar/tree/main/docs/wiki).
When a change to them reaches `main`, the [Wiki workflow](https://github.com/EmaadAkhter/nexify-solar/blob/main/.github/workflows/wiki.yml)
publishes them here. To change the wiki, edit `docs/wiki` in a pull request, ideally the same
one that changes the code it describes. An edit made here in the browser is overwritten by
the next publish.
