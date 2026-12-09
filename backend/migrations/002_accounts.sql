-- People, their organisations and their roles. Written so that it also runs on
-- plain Postgres (local tests): TEXT, separate CREATE INDEX, no row-level TTL;
-- expired sessions and invites are swept when new ones are made.

CREATE TABLE IF NOT EXISTS users (
  user_id UUID PRIMARY KEY,
  email TEXT NOT NULL,           -- lower-cased
  name TEXT NOT NULL,
  pw_hash TEXT NOT NULL,         -- argon2id, PHC string
  created_at TIMESTAMPTZ NOT NULL DEFAULT now()
);
CREATE UNIQUE INDEX IF NOT EXISTS users_by_email ON users (email);

-- role: owner | admin | operator | viewer
CREATE TABLE IF NOT EXISTS memberships (
  org_id TEXT NOT NULL,
  user_id UUID NOT NULL,
  role TEXT NOT NULL,
  created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  PRIMARY KEY (org_id, user_id)
);
CREATE INDEX IF NOT EXISTS memberships_by_user ON memberships (user_id);

-- Sign-in sessions. Only the sha256 of the token is stored.
CREATE TABLE IF NOT EXISTS sessions (
  token_hash TEXT PRIMARY KEY,
  user_id UUID NOT NULL,
  created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  expires_at TIMESTAMPTZ NOT NULL
);
CREATE INDEX IF NOT EXISTS sessions_by_user ON sessions (user_id);

-- Invitations to an org, valid 7 days. Only the sha256 of the code is stored.
CREATE TABLE IF NOT EXISTS invites (
  code_hash TEXT PRIMARY KEY,
  org_id TEXT NOT NULL,
  role TEXT NOT NULL,
  email TEXT,                    -- optional: who it is meant for (shown only)
  created_by TEXT,
  created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
  expires_at TIMESTAMPTZ NOT NULL
);
CREATE INDEX IF NOT EXISTS invites_by_org ON invites (org_id);

-- Who added a device to its org.
ALTER TABLE devices ADD COLUMN IF NOT EXISTS claimed_by TEXT;
