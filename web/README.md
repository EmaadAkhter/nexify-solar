# Web: B2B site and console

Next.js (App Router, TypeScript), D3 for the charts, React Three Fiber + GSAP for the motion.
Live data comes from the Rust backend (`backend/`); Supabase is the older v1 path.

| Path | What |
|---|---|
| `/` `/how-it-works` `/product` `/installers` `/savings` `/pilot` `/about` | Marketing site for installers, PM Surya Ghar vendors, housing societies |
| `/console` | Fleet triage: every site ranked by rupees lost per day, with the cause and the next step |
| `/console/[site]` | Site console: verdict, evidence board, loss river, I–V fingerprint, 3D I–V history, sun clock, case files, robot, hardware |
| `/console/add` | Add a dock with the claim code (or QR) from the control box |
| `/console/login` | Password for live sites, when `CONSOLE_PASSWORD` is set |
| `/api/console/*` | Server-side proxies to the Rust API (claim, code lookup, live SSE stream) |
| `/api/ingest` | v1 only: dock uploads with `x-device-key` (firmware 0.1) |
| `/api/sites`, `/api/sites/[id]` | The same data as JSON |
| `/api/pilot` | Pilot request form |

## Run it

```
cd web
npm install
npm run dev        # http://localhost:3000
```

With no environment variables the whole site and console run on a **simulated demo fleet**
(`src/lib/demo.ts`), labelled "Demo data (simulated)" wherever it appears.

With the Rust backend connected (below), every site comes from it, demo sites included: its
simulator (`SIMULATOR=on`) streams ten virtual docks through the same pipeline as a real one,
so nothing in the console is computed in the browser. `demo.ts` is only the no-backend
fallback.

## Connect the real dock (Rust backend, firmware 0.2+)

1. Run the backend (see [backend/README.md](../backend/README.md)), e.g. `docker compose up -d` in `backend/`.
   Hosted: [DEPLOY.md](../DEPLOY.md) (CockroachDB Cloud, Fly.io, Vercel).
2. Set `NEXIFY_API_URL` (the backend's address), `NEXIFY_API_TOKEN` (its `CONSOLE_TOKEN`) and
   `CONSOLE_PASSWORD` for the web app. The token stays on the server.
3. Provision the dock with `backend/scripts/provision.py`, pair the control box, then on the box
   choose *Setup → Add to web* and scan the QR code. It lands on `/console/add`.
4. The console listens to the backend's live stream (with `LIVE_STREAM=off`, as on Vercel Hobby,
   it refreshes every 30 s instead):
   - **Fleet**: rows update in place as docks report. Search by site, city or device; filter
     by cause (counts on each chip); sort by rupees lost, loss %, energy, last report or name.
     The view is kept in the URL (`?q=&f=&sort=`).
   - **Site page**: pick any of the last 180 days (`?day=YYYY-MM-DD`). Signed in, you can
     edit the site (name, city, size, tariff, location), rename or remove a device,
     acknowledge a case or add notes to it, and send **Clean now** or **Stop** to the robot.
     The command waits on the server until the dock's next upload, about 30 s, or 10 s while
     the robot is moving.
   - Edits go through `/api/console/edit/...`, which passes only the allowed calls and adds
     the token on the server.

### Motion

- Home: `components/site/roof/` is a pinned scroll story. The roof is built from code (no model
  file): a top-down plan drawn in edges lifts into a 3D roof, dust settles, the carriage cleans.
  It renders only on scroll (`frameloop="demand"`), shows a still frame with reduced motion, and
  falls back to text without WebGL.
- How it works: `LayerStepper` animates six situations in 2D; arrow keys step through them.
- Console: `IvHistory` turns one sweep per day into a 3D surface, with a day slider and a table view.

## Connect the real dock (v1, Supabase)

1. Create a free Supabase project. In its SQL editor run `supabase/schema.sql`. Before running,
   change `'change-me'` at the bottom to your own device key.
2. Deploy `web/` to Vercel (root directory `web`). Set `SUPABASE_URL` and
   `SUPABASE_SERVICE_ROLE_KEY` (Supabase → Project settings → API). The key stays on the server.
3. In `firmware/dock/include/secrets.h` set `CLOUD_INGEST_URL` to `https://<your-app>.vercel.app/api/ingest`,
   `CLOUD_DEVICE_ID` to `dock-01` and `CLOUD_DEVICE_KEY` to the key from step 1. Upload the firmware.
4. The rig appears at the top of `/console` as a live site. Pages refresh every 20 s.

Optional: `NEXT_PUBLIC_TARIFF_INR` (₹/kWh, default 7), `RESEND_API_KEY` + `PILOT_INBOX` to email pilot requests.

## Design notes

- One family, Archivo: wide (125%) for headlines, normal width for reading. Tabular numbers everywhere.
- Colours from the panel: cell blue, busbar silver, sunlight amber (amber always means "what the sun should give").
- The clipped-corner `.cell` shape is the mono PV cell; it is used for containers that hold evidence.
- Cause colours (cloud, dust, shade, wiring) were checked for colour-blind separation in light and dark mode.
- The console leads with the verdict sentence, not a chart: that is the product.
