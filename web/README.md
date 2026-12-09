# Web: B2B site and console

Next.js (App Router, TypeScript), D3 for the charts, Supabase (Postgres) for live data.

| Path | What |
|---|---|
| `/` `/how-it-works` `/product` `/installers` `/savings` `/pilot` `/about` | Marketing site for installers, PM Surya Ghar vendors, housing societies |
| `/console` | Fleet triage: every site ranked by rupees lost per day, with the cause and the next step |
| `/console/[site]` | Site console: verdict, evidence board, loss river, I–V fingerprint, sun clock, case files, robot |
| `/api/ingest` | The dock uploads here (`x-device-id`, `x-device-key`) |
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

## Connect the real dock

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
