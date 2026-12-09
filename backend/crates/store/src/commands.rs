//! Console → dock command queue. The console queues a command; the dock gets
//! it in the reply to its next upload (status `sent`) and reports the outcome
//! with a `command` event (status `done` or `failed`). A command nobody
//! picked up within [`COMMAND_TTL_S`] expires: a clean asked for hours ago
//! should not start at a random time.

use crate::*;
use anyhow::Result;
use chrono::Utc;

pub const COMMAND_TTL_S: i64 = 15 * 60;
pub const COMMAND_KINDS: [&str; 2] = ["clean", "stop"];
const COLS: &str =
    "device_id, cmd_id, kind, status, created_at, created_by, sent_at, done_at, result";

/// A time-based uuid for now, with a random node.
pub fn new_timeuuid() -> uuid::Uuid {
    let r = uuid::Uuid::new_v4();
    let b = r.as_bytes();
    uuid::Uuid::new_v1(
        uuid::Timestamp::now(uuid::NoContext),
        &[b[0], b[1], b[2], b[3], b[4], b[5]],
    )
}

impl Store {
    pub async fn queue_command(&self, device_id: &str, kind: &str, by: &str) -> Result<CommandRow> {
        Ok(sqlx::query_as(&format!(
            "INSERT INTO commands (device_id, cmd_id, kind, status, created_at, created_by) \
             VALUES ($1, $2, $3, 'queued', $4, $5) RETURNING {COLS}"
        ))
        .bind(device_id)
        .bind(new_timeuuid())
        .bind(kind)
        .bind(Utc::now())
        .bind(by)
        .fetch_one(&self.db)
        .await?)
    }

    /// Newest first.
    pub async fn commands(&self, device_id: &str, limit: i32) -> Result<Vec<CommandRow>> {
        Ok(sqlx::query_as(&format!(
            "SELECT {COLS} FROM commands WHERE device_id = $1 ORDER BY created_at DESC LIMIT $2"
        ))
        .bind(device_id)
        .bind(limit as i64)
        .fetch_all(&self.db)
        .await?)
    }

    pub async fn command_done(
        &self,
        device_id: &str,
        id: uuid::Uuid,
        status: &str,
        result: &str,
    ) -> Result<()> {
        sqlx::query("UPDATE commands SET status = $1, done_at = now(), result = $2 WHERE device_id = $3 AND cmd_id = $4")
            .bind(status)
            .bind(result)
            .bind(device_id)
            .bind(id)
            .execute(&self.db)
            .await?;
        Ok(())
    }

    /// Commands the dock should get now, oldest first. Marks them sent in
    /// the same statement (so two uploads racing cannot both take one) and
    /// expires stale ones.
    pub async fn take_commands(&self, device_id: &str) -> Result<Vec<CommandRow>> {
        let ttl = format!("{COMMAND_TTL_S} seconds");
        sqlx::query(
            "UPDATE commands SET status = 'expired', done_at = now(), result = 'The dock did not report in time.' \
             WHERE device_id = $1 AND status = 'queued' AND created_at < now() - $2::INTERVAL",
        )
        .bind(device_id)
        .bind(&ttl)
        .execute(&self.db)
        .await?;
        let mut out: Vec<CommandRow> = sqlx::query_as(&format!(
            "UPDATE commands SET status = 'sent', sent_at = now() WHERE device_id = $1 AND status = 'queued' RETURNING {COLS}"
        ))
        .bind(device_id)
        .fetch_all(&self.db)
        .await?;
        out.sort_by_key(|c| c.created_at);
        Ok(out)
    }
}
