-- Console v2: simulated demo sites, case acknowledgements and notes, and a
-- command queue the dock picks up in its upload reply. Safe to re-run.

-- Sites made by the simulator (SIMULATOR=on) carry demo = true, and the console labels them.
ALTER TABLE nexify.sites ADD IF NOT EXISTS demo boolean;
ALTER TABLE nexify.sites_by_org ADD IF NOT EXISTS demo boolean;

-- A person acknowledged the case and/or wrote notes on it. Notes are JSON
-- strings {"t":ms,"by":"...","text":"..."} appended atomically to the list.
ALTER TABLE nexify.cases_by_site ADD IF NOT EXISTS acked_at timestamp;
ALTER TABLE nexify.cases_by_site ADD IF NOT EXISTS acked_by text;
ALTER TABLE nexify.cases_by_site ADD IF NOT EXISTS notes list<text>;

-- Commands from the console to a dock ("clean", "stop"). The dock gets the
-- queued ones in the reply to its next upload and reports back with a
-- "command" event. Newest first; kept 30 days.
CREATE TABLE IF NOT EXISTS nexify.commands_by_device (
  device_id text,
  cmd_id timeuuid,
  kind text,                    -- clean | stop
  status text,                  -- queued | sent | done | failed | expired
  created_at timestamp,
  created_by text,
  sent_at timestamp,
  done_at timestamp,
  result text,
  PRIMARY KEY (device_id, cmd_id)
) WITH CLUSTERING ORDER BY (cmd_id DESC)
  AND default_time_to_live = 2592000;
