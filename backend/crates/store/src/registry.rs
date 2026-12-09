//! Orgs, sites, devices, claim codes, API tokens and cases.

use crate::*;
use anyhow::Result;

/// Outcome of trying to claim a device for a site.
#[derive(Debug, PartialEq, Eq)]
pub enum ClaimResult {
    Claimed,
    /// Already belongs to an org (maybe this one).
    AlreadyClaimed(Option<String>),
    UnknownDevice,
}

const DEVICE_COLS: &str =
    "device_id, kind, key_ver, org_id, site_id, name, fw, registered_at, claimed_at, revoked";
const SITE_COLS: &str = "site_id, org_id, name, city, lat, lon, system_kw, tariff_inr, demo";
const CASE_COLS: &str =
    "site_id, case_id, device_id, opened, cause, title, outcome, steps, acked_at, acked_by, notes";
/// Claim codes live this long.
const CODE_TTL_S: i64 = 900;

impl Store {
    /// Register a device at flashing time. Returns false if it already exists.
    pub async fn register_device(&self, device_id: &str, kind: &str, key_ver: i32) -> Result<bool> {
        let r = sqlx::query(
            "INSERT INTO devices (device_id, kind, key_ver, registered_at, revoked) VALUES ($1, $2, $3, now(), false) \
             ON CONFLICT (device_id) DO NOTHING",
        )
        .bind(device_id)
        .bind(kind)
        .bind(key_ver)
        .execute(&self.db)
        .await?;
        Ok(r.rows_affected() == 1)
    }

    pub async fn device(&self, device_id: &str) -> Result<Option<DeviceRow>> {
        Ok(sqlx::query_as(&format!(
            "SELECT {DEVICE_COLS} FROM devices WHERE device_id = $1"
        ))
        .bind(device_id)
        .fetch_optional(&self.db)
        .await?)
    }

    /// Every device of an org (for the firmware page).
    pub async fn org_devices(&self, org_id: &str) -> Result<Vec<DeviceRow>> {
        Ok(sqlx::query_as(&format!(
            "SELECT {DEVICE_COLS} FROM devices WHERE org_id = $1 ORDER BY device_id"
        ))
        .bind(org_id)
        .fetch_all(&self.db)
        .await?)
    }

    pub async fn set_fw(&self, device_id: &str, fw: &str) -> Result<()> {
        sqlx::query("UPDATE devices SET fw = $1 WHERE device_id = $2")
            .bind(fw)
            .bind(device_id)
            .execute(&self.db)
            .await?;
        Ok(())
    }

    /// Bind a device to an org and site. A conditional update (only while
    /// unclaimed) in one serializable statement, so two people typing the
    /// same code cannot both win.
    pub async fn claim_device(
        &self,
        device_id: &str,
        org_id: &str,
        site_id: &str,
        name: &str,
        claimed_by: &str,
    ) -> Result<ClaimResult> {
        let r = sqlx::query(
            "UPDATE devices SET org_id = $1, site_id = $2, name = $3, claimed_at = now(), claimed_by = $5 \
             WHERE device_id = $4 AND org_id IS NULL",
        )
        .bind(org_id)
        .bind(site_id)
        .bind(name)
        .bind(device_id)
        .bind(claimed_by)
        .execute(&self.db)
        .await?;
        if r.rows_affected() == 1 {
            return Ok(ClaimResult::Claimed);
        }
        Ok(match self.device(device_id).await? {
            None => ClaimResult::UnknownDevice,
            Some(d) => ClaimResult::AlreadyClaimed(d.org_id),
        })
    }

    pub async fn site_devices(&self, site_id: &str) -> Result<Vec<SiteDeviceRow>> {
        Ok(sqlx::query_as(
            "SELECT device_id, kind, name FROM devices WHERE site_id = $1 ORDER BY device_id",
        )
        .bind(site_id)
        .fetch_all(&self.db)
        .await?)
    }

    /// Store a fresh claim code. Returns false on the (rare) collision with
    /// a live code. Expired codes are swept first.
    pub async fn put_claim_code(&self, code: &str, device_id: &str) -> Result<bool> {
        sqlx::query("DELETE FROM pairing_codes WHERE created_at < now() - $1::INTERVAL")
            .bind(format!("{CODE_TTL_S} seconds"))
            .execute(&self.db)
            .await?;
        let r = sqlx::query(
            "INSERT INTO pairing_codes (code, device_id, created_at) VALUES ($1, $2, now()) ON CONFLICT (code) DO NOTHING",
        )
        .bind(code)
        .bind(device_id)
        .execute(&self.db)
        .await?;
        Ok(r.rows_affected() == 1)
    }

    pub async fn claim_code_device(&self, code: &str) -> Result<Option<String>> {
        let r: Option<(String,)> = sqlx::query_as(
            "SELECT device_id FROM pairing_codes WHERE code = $1 AND created_at >= now() - $2::INTERVAL",
        )
        .bind(code)
        .bind(format!("{CODE_TTL_S} seconds"))
        .fetch_optional(&self.db)
        .await?;
        Ok(r.map(|r| r.0))
    }

    pub async fn delete_claim_code(&self, code: &str) -> Result<()> {
        sqlx::query("DELETE FROM pairing_codes WHERE code = $1")
            .bind(code)
            .execute(&self.db)
            .await?;
        Ok(())
    }

    pub async fn put_token(&self, token: &str, org_id: &str, label: &str) -> Result<()> {
        sqlx::query(
            "INSERT INTO api_tokens (token_hash, org_id, label, created_at) VALUES ($1, $2, $3, now()) \
             ON CONFLICT (token_hash) DO UPDATE SET org_id = excluded.org_id, label = excluded.label",
        )
            .bind(domain::auth::sha256_hex(token))
            .bind(org_id)
            .bind(label)
            .execute(&self.db)
            .await?;
        Ok(())
    }

    pub async fn token_org(&self, token: &str) -> Result<Option<String>> {
        let r: Option<(String,)> =
            sqlx::query_as("SELECT org_id FROM api_tokens WHERE token_hash = $1")
                .bind(domain::auth::sha256_hex(token))
                .fetch_optional(&self.db)
                .await?;
        Ok(r.map(|r| r.0))
    }

    pub async fn ensure_org(&self, org_id: &str, name: &str) -> Result<()> {
        sqlx::query(
            "INSERT INTO orgs (org_id, name) VALUES ($1, $2) ON CONFLICT (org_id) DO NOTHING",
        )
        .bind(org_id)
        .bind(name)
        .execute(&self.db)
        .await?;
        Ok(())
    }

    pub async fn put_site(&self, s: &SiteRow) -> Result<()> {
        sqlx::query(&format!(
            "INSERT INTO sites ({SITE_COLS}) VALUES ($1, $2, $3, $4, $5, $6, $7, $8, $9) \
             ON CONFLICT (site_id) DO UPDATE SET org_id = excluded.org_id, name = excluded.name, city = excluded.city, \
             lat = excluded.lat, lon = excluded.lon, system_kw = excluded.system_kw, tariff_inr = excluded.tariff_inr, \
             demo = excluded.demo"
        ))
        .bind(&s.site_id)
        .bind(&s.org_id)
        .bind(&s.name)
        .bind(&s.city)
        .bind(s.lat)
        .bind(s.lon)
        .bind(s.system_kw)
        .bind(s.tariff_inr)
        .bind(s.demo)
        .execute(&self.db)
        .await?;
        Ok(())
    }

    pub async fn site(&self, site_id: &str) -> Result<Option<SiteRow>> {
        Ok(
            sqlx::query_as(&format!("SELECT {SITE_COLS} FROM sites WHERE site_id = $1"))
                .bind(site_id)
                .fetch_optional(&self.db)
                .await?,
        )
    }

    pub async fn sites(&self, org_id: &str) -> Result<Vec<SiteRow>> {
        Ok(sqlx::query_as(&format!(
            "SELECT {SITE_COLS} FROM sites WHERE org_id = $1 ORDER BY site_id"
        ))
        .bind(org_id)
        .fetch_all(&self.db)
        .await?)
    }

    /// Write a case's machine-made columns. Acknowledgement and notes are
    /// left alone, so the cases worker never overwrites what a person wrote.
    pub async fn put_case(&self, c: &CaseRow) -> Result<()> {
        sqlx::query(
            "INSERT INTO cases (site_id, case_id, device_id, opened, cause, title, outcome, steps) \
             VALUES ($1, $2, $3, $4, $5, $6, $7, $8) \
             ON CONFLICT (site_id, case_id) DO UPDATE SET device_id = excluded.device_id, opened = excluded.opened, \
             cause = excluded.cause, title = excluded.title, outcome = excluded.outcome, steps = excluded.steps",
        )
        .bind(&c.site_id)
        .bind(c.case_id)
        .bind(&c.device_id)
        .bind(c.opened)
        .bind(&c.cause)
        .bind(&c.title)
        .bind(&c.outcome)
        .bind(&c.steps)
        .execute(&self.db)
        .await?;
        Ok(())
    }

    pub async fn case(&self, site_id: &str, case_id: uuid::Uuid) -> Result<Option<CaseRow>> {
        Ok(sqlx::query_as(&format!(
            "SELECT {CASE_COLS} FROM cases WHERE site_id = $1 AND case_id = $2"
        ))
        .bind(site_id)
        .bind(case_id)
        .fetch_optional(&self.db)
        .await?)
    }

    /// Newest first.
    pub async fn cases(&self, site_id: &str, limit: i32) -> Result<Vec<CaseRow>> {
        Ok(sqlx::query_as(&format!(
            "SELECT {CASE_COLS} FROM cases WHERE site_id = $1 ORDER BY opened DESC LIMIT $2"
        ))
        .bind(site_id)
        .bind(limit as i64)
        .fetch_all(&self.db)
        .await?)
    }

    pub async fn ack_case(&self, site_id: &str, case_id: uuid::Uuid, by: &str) -> Result<()> {
        sqlx::query(
            "UPDATE cases SET acked_at = now(), acked_by = $1 WHERE site_id = $2 AND case_id = $3",
        )
        .bind(by)
        .bind(site_id)
        .bind(case_id)
        .execute(&self.db)
        .await?;
        Ok(())
    }

    /// Append a note (a JSON string) to a case; atomic, so two people can write at once.
    pub async fn add_case_note(
        &self,
        site_id: &str,
        case_id: uuid::Uuid,
        note: &str,
    ) -> Result<()> {
        sqlx::query(
            "UPDATE cases SET notes = array_append(notes, $1) WHERE site_id = $2 AND case_id = $3",
        )
        .bind(note)
        .bind(site_id)
        .bind(case_id)
        .execute(&self.db)
        .await?;
        Ok(())
    }

    pub async fn rename_device(&self, device_id: &str, name: &str) -> Result<()> {
        sqlx::query("UPDATE devices SET name = $1 WHERE device_id = $2")
            .bind(name)
            .bind(device_id)
            .execute(&self.db)
            .await?;
        Ok(())
    }

    /// Take a device off its site and org, so it can be claimed again.
    /// Conditional on still belonging to `org_id`; false if it did not.
    pub async fn unclaim_device(&self, device_id: &str, org_id: &str) -> Result<bool> {
        let r = sqlx::query(
            "UPDATE devices SET org_id = NULL, site_id = NULL, name = NULL, claimed_at = NULL, claimed_by = NULL \
             WHERE device_id = $1 AND org_id = $2",
        )
        .bind(device_id)
        .bind(org_id)
        .execute(&self.db)
        .await?;
        Ok(r.rows_affected() == 1)
    }
}
