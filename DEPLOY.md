# Deploying Nexify

Three services, all with a free tier:

| Part | Where | Free amount (Dec 2026) |
|---|---|---|
| Database | CockroachDB Cloud, **Basic** plan | 50M request units + 10 GiB storage a month |
| API, workers, simulator, NATS | Fly.io, one machine + 1 GB volume | Free plan: $5 of usage a month. This app needs about $4 |
| Website and console | Vercel, **Hobby** plan | free for non-commercial use |

Do the steps in this order: the database URL goes into Fly, and the Fly URL goes into Vercel.

## 1. Database: CockroachDB Cloud

1. Sign up at <https://cockroachlabs.cloud/signup>.
2. **Create cluster** → plan **Basic** → cloud **AWS** → region **Mumbai (ap-south-1)** if offered, otherwise Singapore.
3. Under **Resource limits**, keep the free amounts (don't pick "unlimited"). At the limit the
   cluster pauses until the next month instead of billing you. You get emails at 50 %, 75 % and 100 %.
4. **Connect** → create a SQL user and save its password. Choose **General connection string**.
   It looks like:
   ```
   postgresql://USER:PASSWORD@xxx.cockroachlabs.cloud:26257/defaultdb?sslmode=verify-full
   ```
   That's your `DATABASE_URL`. The tables are created by the API on its first start.

## 2. Backend: Fly.io

1. Sign up at <https://fly.io/app/sign-up> and install the CLI: `curl -L https://fly.io/install.sh | sh`, then `fly auth login`.
2. From `backend/`:
   ```
   cd backend
   fly launch --no-deploy --copy-config      # keeps fly.toml; pick a unique app name if asked
   fly volumes create nexify_data --size 1 --region sin
   fly secrets set \
     DATABASE_URL='postgresql://USER:PASSWORD@xxx.cockroachlabs.cloud:26257/defaultdb?sslmode=verify-full' \
     DEVICE_MASTER_KEY=$(openssl rand -hex 32) \
     CONSOLE_TOKEN=$(openssl rand -hex 24) \
     PROVISION_TOKEN=$(openssl rand -hex 24) \
     CONSOLE_URL=https://YOUR-SITE.vercel.app
   fly deploy
   ```
   Write down `CONSOLE_TOKEN` and `PROVISION_TOKEN` before the terminal scrolls away
   (`fly secrets list` shows only their names). **Never change `DEVICE_MASTER_KEY`** after
   docks are provisioned: every device key is derived from it.
3. Check: `curl https://YOUR-APP.fly.dev/v1/health` → `{"ok":true,"db":true,"nats":true,...}`.
   On the first start the simulator writes 14 days of history for the ten demo sites; that takes a few minutes.

What's in `fly.toml`: one `shared-cpu-1x` machine with 512 MB, never stopped (the workers and
simulator run all the time), region `sin` (Singapore, the closest Fly region; the database stays in Mumbai). The simulator samples every 30 s and rollups are
written every 15 s, to stay well inside the database's free request units. To turn the demo docks
off, set `SIMULATOR = "off"` in `fly.toml` and `fly deploy`.

## 2b. Backend without a card: Render (instead of Fly.io)

Fly.io needs a card on the account. Render's free plan doesn't, but it sleeps after 15
minutes without requests and takes about a minute to wake (the demo docks catch up from
the database when it does). `render.yaml` in the repo root describes the service.

1. Sign up at <https://dashboard.render.com/register> with GitHub, and allow Render access to `nexify-solar`.
2. **New → Blueprint** → pick `nexify-solar` → Render reads `render.yaml`.
3. Fill in the secrets it asks for: `DATABASE_URL`, `DEVICE_MASTER_KEY`, `CONSOLE_TOKEN`,
   `PROVISION_TOKEN`, `CONSOLE_URL` (your Vercel URL). **Apply**. The first build takes ~10 minutes.
4. Check `https://nexify-api-XXXX.onrender.com/v1/health`, and use that URL as `NEXIFY_API_URL` below.

## 3. Website: Vercel

1. Sign up at <https://vercel.com/signup> with GitHub and **Add New → Project** → import `nexify-solar`.
2. **Root Directory:** `web`. Framework: Next.js (detected).
3. Environment variables:

   | Name | Value |
   |---|---|
   | `NEXIFY_API_URL` | `https://YOUR-APP.fly.dev` |
   | `NEXIFY_API_TOKEN` | the `CONSOLE_TOKEN` from step 2 |
   | `CONSOLE_PASSWORD` | a password for the console |
   | `LIVE_STREAM` | `off` (the console refreshes every 30 s; a live stream held open uses up Hobby's free function hours) |

4. **Deploy**. If the Vercel URL differs from what you put in `CONSOLE_URL`, run
   `fly secrets set CONSOLE_URL=https://the-real-url.vercel.app` (Fly restarts the app).

## 4. Docks

Provision each dock against the hosted API, then set its URL:

```
python3 backend/scripts/provision.py --api https://YOUR-APP.fly.dev --token PROVISION_TOKEN --port /dev/ttyUSB0
```

On the dock's serial console: `pair url https://YOUR-APP.fly.dev` (or set `CLOUD_API_URL` in
`firmware/dock/include/secrets.h` before flashing).

## Accounts

People sign up at `/console/signup`. Each account gets its own organisation (or joins one
through an invitation link from the Team page), and every request is checked against the
person's role there: viewer, operator (Clean now, cases), admin (add/remove docks, edit
sites, invite) or owner (manage admins, rename). A dock's claim code adds it to the org the
person is working in. Sessions last 30 days, invitations 7 days, both stored as hashes.

The first time after this change: sign up, open **Team**, and enter the old
`CONSOLE_PASSWORD` under **Nexify team** to become an owner of `CONSOLE_ORG` (the org with
the demo sites and any docks claimed before accounts). No new secrets or env vars are needed.

## Alerts: email, SMS, WhatsApp

The console's **Alerts** page sets who hears about a site that needs a person (wiring, new
shade, a faulty reference cell, a stopped robot, a clean that did not help; never dust). By
default every owner and admin is emailed. Each channel needs its provider's keys on the
backend; without them the channel is saved but skipped, and the page says so.

| Env var | What |
|---|---|
| `RESEND_API_KEY` | [Resend](https://resend.com) API key for email (free tier: 3,000 a month). |
| `ALERT_EMAIL_FROM` | Sender, e.g. `Nexify <alerts@yourdomain.com>` on a domain verified in Resend. Without a domain, Resend's `onboarding@resend.dev` only delivers to your own Resend address. |
| `TWILIO_ACCOUNT_SID`, `TWILIO_AUTH_TOKEN` | [Twilio](https://www.twilio.com) account, for SMS and WhatsApp. |
| `TWILIO_SMS_FROM` | A Twilio number that can send SMS to your country (`+1…`). |
| `TWILIO_WHATSAPP_FROM` | A WhatsApp sender in Twilio, e.g. the sandbox `+14155238886`. |

WhatsApp note: free-form messages only reach a number that messaged your sender in the last
24 hours (with the sandbox, each phone first sends the sandbox's `join …` code). For real use,
register a WhatsApp sender in Twilio and get a message template approved. Use **Send a test
alert** on the Alerts page after adding keys; each delivery's result shows there and in the log.

## Firmware updates over Wi-Fi

From 0.3.0 the dock firmware has two app slots, so it can update itself. The partition table
changed, so flash each dock **once more over USB** (`pio run -t upload` in `firmware/dock`);
after that, updates go over Wi-Fi:

```
cd firmware/dock && pio run          # bump FW_VERSION in src/version.h first
python3 ../../backend/scripts/release_fw.py --api https://YOUR-API --token PROVISION_TOKEN --notes "What changed"
```

Then open **Firmware** in the console and press Update (one dock or all). The dock fetches the
build on its next upload while the robot is parked, checks its SHA-256, restarts on it, and goes
back to the old build by itself if the new one cannot reach the cloud within 15 minutes.

## MQTT over TLS (optional)

Without it docks post to HTTPS every 30 s, which is all Render's free plan can host. With
it, each dock keeps one TLS connection to an MQTT broker with **its own certificate**, so a
console "Clean now" reaches it in about a second. HTTPS stays as the fallback.

The broker is a separate small server (any VM with Docker; Render cannot host it, since it
needs a raw TCP port). Mosquitto with mutual TLS is ready in `backend/docker-compose.yml`:

```
cd backend
deploy/mqtt/make_certs.sh mqtt.yourdomain.com      # CA + broker certificate, in deploy/mqtt/certs/
docker compose --profile mqtt up -d mosquitto       # port 8883, client certificates required
```

Then give the API (Render → Environment):

| Env var | Value |
|---|---|
| `MQTT_URL` | `mqtts://mqtt.yourdomain.com:8883` |
| `MQTT_CA_CERT` | `deploy/mqtt/certs/ca.crt`, with newlines written as `\n` (the script prints it) |
| `MQTT_CA_KEY` | `deploy/mqtt/certs/ca.key`, the same way. Secret: it signs dock certificates. |

How it works: the API connects out to the broker with a certificate it issues itself
(`nexify-backend`). Each dock, on its next hourly check, makes a private key that never leaves
it, sends a signing request to `POST /v1/device/mqtt` (HMAC-signed), and gets a two-year
certificate with its device id as the name. The broker's ACL (`deploy/mqtt/acl`) lets a dock
use only `nexify/<its id>/up` and `/down`, and the API still checks the HMAC on every upload.
On the dock, `mqtt` on the serial console shows the link; `mqtt reset` drops its certificate.
`python3 backend/scripts/mqtt_e2e.py --api … --broker host:8883` tests the whole path.

Docks need firmware 0.4.0 or later for MQTT (an over-the-air update from 0.3.0 is enough).

## Updating

- Backend: `cd backend && fly deploy`. Migrations run on start and are safe to repeat.
- Website: push to `main`; Vercel deploys it.
- Logs: `fly logs`, and Vercel → Project → Logs.
