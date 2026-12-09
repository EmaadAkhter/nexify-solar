//! Firmware releases (stored in 64 KiB chunks) and per-device rollouts.

use crate::*;
use anyhow::Result;
use chrono::{DateTime, Utc};
use serde::Serialize;
use sqlx::FromRow;

#[derive(Debug, Clone, Serialize, FromRow)]
pub struct ReleaseRow {
    pub kind: String,
    pub version: String,
    pub size: i64,
    pub sha256: String,
    pub notes: Option<String>,
    pub uploaded_by: Option<String>,
    pub created_at: DateTime<Utc>,
}

#[derive(Debug, Clone, Serialize, FromRow)]
pub struct RolloutRow {
    pub device_id: String,
    pub version: String,
    pub from_version: Option<String>,
    pub status: String,
    pub detail: Option<String>,
    pub requested_by: Option<String>,
    pub attempts: i32,
    pub created_at: DateTime<Utc>,
    pub updated_at: DateTime<Utc>,
}

const REL: &str = "kind, version, size, sha256, notes, uploaded_by, created_at";
const ROL: &str = "device_id, version, from_version, status, detail, requested_by, attempts, created_at, updated_at";

impl Store {
    /// Store a release, replacing any earlier upload of the same version.
    pub async fn put_release(
        &self,
        kind: &str,
        version: &str,
        image: &[u8],
        sha256: &str,
        notes: Option<&str>,
        by: &str,
    ) -> Result<ReleaseRow> {
        let mut tx = self.db.begin().await?;
        sqlx::query("DELETE FROM firmware_chunks WHERE kind = $1 AND version = $2")
            .bind(kind)
            .bind(version)
            .execute(&mut *tx)
            .await?;
        for (i, part) in image.chunks(domain::firmware::CHUNK).enumerate() {
            sqlx::query(
                "INSERT INTO firmware_chunks (kind, version, idx, data) VALUES ($1, $2, $3, $4)",
            )
            .bind(kind)
            .bind(version)
            .bind(i as i32)
            .bind(part)
            .execute(&mut *tx)
            .await?;
        }
        let row = sqlx::query_as(&format!(
            "INSERT INTO firmware_releases (kind, version, size, sha256, notes, uploaded_by, created_at) \
             VALUES ($1, $2, $3, $4, $5, $6, now()) \
             ON CONFLICT (kind, version) DO UPDATE SET size = excluded.size, sha256 = excluded.sha256, \
             notes = excluded.notes, uploaded_by = excluded.uploaded_by, created_at = excluded.created_at \
             RETURNING {REL}"
        ))
        .bind(kind)
        .bind(version)
        .bind(image.len() as i64)
        .bind(sha256)
        .bind(notes)
        .bind(by)
        .fetch_one(&mut *tx)
        .await?;
        tx.commit().await?;
        Ok(row)
    }

    pub async fn releases(&self) -> Result<Vec<ReleaseRow>> {
        Ok(sqlx::query_as(&format!(
            "SELECT {REL} FROM firmware_releases ORDER BY kind, created_at DESC"
        ))
        .fetch_all(&self.db)
        .await?)
    }

    pub async fn release(&self, kind: &str, version: &str) -> Result<Option<ReleaseRow>> {
        Ok(sqlx::query_as(&format!(
            "SELECT {REL} FROM firmware_releases WHERE kind = $1 AND version = $2"
        ))
        .bind(kind)
        .bind(version)
        .fetch_optional(&self.db)
        .await?)
    }

    /// The whole image, chunks joined in order.
    pub async fn release_image(&self, kind: &str, version: &str) -> Result<Vec<u8>> {
        let parts: Vec<(Vec<u8>,)> = sqlx::query_as(
            "SELECT data FROM firmware_chunks WHERE kind = $1 AND version = $2 ORDER BY idx",
        )
        .bind(kind)
        .bind(version)
        .fetch_all(&self.db)
        .await?;
        Ok(parts.into_iter().flat_map(|(d,)| d).collect())
    }

    pub async fn delete_release(&self, kind: &str, version: &str) -> Result<()> {
        let mut tx = self.db.begin().await?;
        for q in [
            "DELETE FROM firmware_chunks WHERE kind = $1 AND version = $2",
            "DELETE FROM firmware_releases WHERE kind = $1 AND version = $2",
        ] {
            sqlx::query(q)
                .bind(kind)
                .bind(version)
                .execute(&mut *tx)
                .await?;
        }
        tx.commit().await?;
        Ok(())
    }

    /// Point a device at a version (replaces any earlier rollout).
    pub async fn set_rollout(
        &self,
        device_id: &str,
        version: &str,
        from: Option<&str>,
        by: &str,
    ) -> Result<RolloutRow> {
        Ok(sqlx::query_as(&format!(
            "INSERT INTO firmware_rollouts (device_id, version, from_version, status, requested_by, attempts, created_at, updated_at) \
             VALUES ($1, $2, $3, 'pending', $4, 0, now(), now()) \
             ON CONFLICT (device_id) DO UPDATE SET version = excluded.version, from_version = excluded.from_version, \
             status = 'pending', detail = NULL, requested_by = excluded.requested_by, attempts = 0, \
             created_at = now(), updated_at = now() RETURNING {ROL}"
        ))
        .bind(device_id)
        .bind(version)
        .bind(from)
        .bind(by)
        .fetch_one(&self.db)
        .await?)
    }

    pub async fn rollout(&self, device_id: &str) -> Result<Option<RolloutRow>> {
        Ok(sqlx::query_as(&format!(
            "SELECT {ROL} FROM firmware_rollouts WHERE device_id = $1"
        ))
        .bind(device_id)
        .fetch_optional(&self.db)
        .await?)
    }

    /// Rollouts for every device of an org.
    pub async fn org_rollouts(&self, org_id: &str) -> Result<Vec<RolloutRow>> {
        Ok(sqlx::query_as(&format!(
            "SELECT {} FROM firmware_rollouts r JOIN devices d ON d.device_id = r.device_id \
             WHERE d.org_id = $1 ORDER BY r.updated_at DESC",
            ROL.split(", ")
                .map(|c| format!("r.{c}"))
                .collect::<Vec<_>>()
                .join(", ")
        ))
        .bind(org_id)
        .fetch_all(&self.db)
        .await?)
    }

    /// Move a rollout to `status`, but only while it still targets `version`
    /// and is still in flight (pending, downloading or installed), so an old
    /// or late report never overwrites a newer rollout or a final outcome.
    /// `bump` counts a failed attempt. Returns false if nothing matched.
    pub async fn rollout_status(
        &self,
        device_id: &str,
        version: &str,
        status: &str,
        detail: Option<&str>,
        bump: bool,
    ) -> Result<bool> {
        let r = sqlx::query(
            "UPDATE firmware_rollouts SET status = $3, detail = COALESCE($4, detail), \
             attempts = attempts + $5, updated_at = now() \
             WHERE device_id = $1 AND version = $2 AND status IN ('pending', 'downloading', 'installed')",
        )
        .bind(device_id)
        .bind(version)
        .bind(status)
        .bind(detail)
        .bind(if bump { 1 } else { 0 })
        .execute(&self.db)
        .await?;
        Ok(r.rows_affected() > 0)
    }
}
