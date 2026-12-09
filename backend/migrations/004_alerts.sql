-- Alerts when a site needs a person (wiring, shade, a faulty reference,
-- a stopped robot, or a clean that did not bring the output back).

-- Who gets them, per org. With no row the defaults apply: email to the
-- org's owners and admins.
CREATE TABLE IF NOT EXISTS alert_settings (
  org_id TEXT PRIMARY KEY,
  email_on BOOL NOT NULL DEFAULT true,
  email_members BOOL NOT NULL DEFAULT true,   -- owners and admins
  emails TEXT NOT NULL DEFAULT '',            -- extra addresses, comma separated
  sms_on BOOL NOT NULL DEFAULT false,
  whatsapp_on BOOL NOT NULL DEFAULT false,
  phones TEXT NOT NULL DEFAULT '',            -- E.164 numbers, comma separated
  include_simulated BOOL NOT NULL DEFAULT false,
  updated_by TEXT,
  updated_at TIMESTAMPTZ NOT NULL DEFAULT now()
);

-- Every delivery attempt. One row per alert, channel and recipient, so a
-- redelivered alert is never sent twice. status: sent | failed | skipped.
CREATE TABLE IF NOT EXISTS alert_log (
  alert_id TEXT NOT NULL,
  channel TEXT NOT NULL,                      -- email | sms | whatsapp
  recipient TEXT NOT NULL,
  org_id TEXT NOT NULL,
  site_id TEXT,
  title TEXT NOT NULL,
  status TEXT NOT NULL,
  detail TEXT,
  created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  PRIMARY KEY (alert_id, channel, recipient)
);
CREATE INDEX IF NOT EXISTS alert_log_by_org ON alert_log (org_id, created_at DESC);
