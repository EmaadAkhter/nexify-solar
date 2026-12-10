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
   Hosted: [docs/deployment.md](../docs/deployment.md) (CockroachDB Cloud, Fly.io, Vercel).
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

### Motion, 3D and the posters

- Every 3D scene is built from code (`components/site/three/model.tsx`, no model files) and has a
  still poster rendered from the same scene (`public/media/`). The poster paints first and is the
  LCP image. The live scene loads on idle only when `canRun3D()` passes: a 1024 px+ screen with a
  fine pointer, WebGL2, 4+ cores, 4+ GB memory, no Save-Data, no 2G/3G, no reduced motion. Slow
  first frames or a lost WebGL context put the poster back.
- Home hero (`components/site/Hero.tsx`): the dock running its loop, dust, sweep, recovery, with a
  simulated readout. Product page (`ProductViewer.tsx`): turn the dock and pull the parts apart.
  Home roof story (`roof/`): the pinned 2D-to-3D scroll; GSAP loads only for the live version.
- Re-render the posters after changing a scene: `npm run dev`, then `node scripts/posters.mjs`
  (uses the dev-only `/render` page).
- Design tokens and component states: `/styleguide` (not linked, not indexed).

### Security headers

`src/proxy.ts` sets a nonce-based Content-Security-Policy on every page (`src/lib/csp.ts`), so pages
render per request. The marketing site allows no inline styles; `/console` allows inline style
attributes only, because its charts set them.
