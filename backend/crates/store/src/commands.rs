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

/// A time-based uuid for now, with a random node.
pub fn new_timeuuid() -> scylla::value::CqlTimeuuid {
    let r = uuid::Uuid::new_v4();
    let b = r.as_bytes();
    let ts = uuid::Timestamp::now(uuid::NoContext);
    scylla::value::CqlTimeuuid::from(uuid::Uuid::new_v1(
        ts,
        &[b[0], b[1], b[2], b[3], b[4], b[5]],
    ))
}

impl Store {
    pub async fn queue_command(&self, device_id: &str, kind: &str, by: &str) -> Result<CommandRow> {
        let id = new_timeuuid();
        let now = Utc::now();
        self.s
            .execute_unpaged(
                &self.q.put_command,
                (device_id, id, kind, "queued", now, by),
            )
            .await?;
        Ok(CommandRow {
            device_id: device_id.to_owned(),
            cmd_id: id,
            kind: Some(kind.to_owned()),
            status: Some("queued".into()),
            created_at: Some(now),
            created_by: Some(by.to_owned()),
            sent_at: None,
            done_at: None,
            result: None,
        })
    }

    /// Newest first.
    pub async fn commands(&self, device_id: &str, limit: i32) -> Result<Vec<CommandRow>> {
        let res = self
            .s
            .execute_unpaged(&self.q.commands, (device_id, limit))
            .await?
            .into_rows_result()?;
        Ok(res.rows::<CommandRow>()?.collect::<Result<_, _>>()?)
    }

    pub async fn command_sent(
        &self,
        device_id: &str,
        id: scylla::value::CqlTimeuuid,
    ) -> Result<()> {
        self.s
            .execute_unpaged(&self.q.command_sent, (Utc::now(), device_id, id))
            .await?;
        Ok(())
    }

    pub async fn command_done(
        &self,
        device_id: &str,
        id: scylla::value::CqlTimeuuid,
        status: &str,
        result: &str,
    ) -> Result<()> {
        self.s
            .execute_unpaged(
                &self.q.command_done,
                (status, Utc::now(), result, device_id, id),
            )
            .await?;
        Ok(())
    }

    /// Commands the dock should get now, oldest first; marks them sent and
    /// expires stale ones.
    pub async fn take_commands(&self, device_id: &str) -> Result<Vec<CommandRow>> {
        let now = Utc::now().timestamp();
        let mut out = vec![];
        for c in self.commands(device_id, 20).await? {
            if c.status.as_deref() != Some("queued") {
                continue;
            }
            let age = now - c.created_at.map_or(now, |t| t.timestamp());
            if age > COMMAND_TTL_S {
                self.command_done(
                    device_id,
                    c.cmd_id,
                    "expired",
                    "The dock did not report in time.",
                )
                .await?;
                continue;
            }
            self.command_sent(device_id, c.cmd_id).await?;
            out.push(c);
        }
        out.reverse();
        Ok(out)
    }
}
