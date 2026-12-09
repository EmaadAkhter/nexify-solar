//! Cassandra access. One prepared statement per query, one table per query
//! shape (see `migrations/001_init.cql`). All writes are idempotent upserts,
//! so the workers can safely re-process a JetStream message.

mod commands;
mod registry;
mod rows;
mod telemetry;

pub use commands::{COMMAND_KINDS, COMMAND_TTL_S, new_timeuuid};
pub use registry::ClaimResult;
pub use rows::*;
pub use telemetry::{days_between, event_uuid, months_between};

use anyhow::{Context, Result};
use scylla::client::session::Session;
use scylla::client::session_builder::SessionBuilder;
use scylla::statement::prepared::PreparedStatement;
use std::sync::Arc;
use std::time::Duration;

#[derive(Clone)]
pub struct Store {
    pub(crate) s: Arc<Session>,
    pub(crate) q: Arc<Prepared>,
}

pub(crate) struct Prepared {
    // telemetry
    pub insert_reading: PreparedStatement,
    pub readings_day: PreparedStatement,
    pub insert_sweep: PreparedStatement,
    pub sweeps_month: PreparedStatement,
    pub sweeps_range: PreparedStatement,
    pub insert_event: PreparedStatement,
    pub events_month: PreparedStatement,
    pub upsert_rollup: PreparedStatement,
    pub rollups_day: PreparedStatement,
    pub upsert_loss_hour: PreparedStatement,
    pub loss_hours_month: PreparedStatement,
    pub upsert_state: PreparedStatement,
    pub get_state: PreparedStatement,
    pub upsert_attachment: PreparedStatement,
    pub attachments: PreparedStatement,
    // registry
    pub insert_device: PreparedStatement,
    pub get_device: PreparedStatement,
    pub touch_device: PreparedStatement,
    pub claim_device: PreparedStatement,
    pub insert_device_by_site: PreparedStatement,
    pub delete_device_by_site: PreparedStatement,
    pub devices_by_site: PreparedStatement,
    pub put_code: PreparedStatement,
    pub get_code: PreparedStatement,
    pub delete_code: PreparedStatement,
    pub put_token: PreparedStatement,
    pub get_token: PreparedStatement,
    pub put_org: PreparedStatement,
    pub put_site: PreparedStatement,
    pub put_site_by_org: PreparedStatement,
    pub get_site: PreparedStatement,
    pub sites_by_org: PreparedStatement,
    pub put_case: PreparedStatement,
    pub cases_by_site: PreparedStatement,
    pub get_case: PreparedStatement,
    pub ack_case: PreparedStatement,
    pub note_case: PreparedStatement,
    pub rename_device: PreparedStatement,
    pub put_command: PreparedStatement,
    pub commands: PreparedStatement,
    pub command_sent: PreparedStatement,
    pub command_done: PreparedStatement,
    pub unclaim_device: PreparedStatement,
}

impl Store {
    /// Connect, retrying while the cluster boots (Cassandra takes about a minute cold).
    pub async fn connect(nodes: &[String], migrations_dir: Option<&str>) -> Result<Self> {
        let mut last = None;
        let mut session = None;
        for attempt in 0..30 {
            match SessionBuilder::new().known_nodes(nodes).build().await {
                Ok(s) => {
                    session = Some(s);
                    break;
                }
                Err(e) => {
                    tracing::warn!(attempt, "scylla not ready: {e}");
                    last = Some(e);
                    tokio::time::sleep(Duration::from_secs(2)).await;
                }
            }
        }
        let s = match session {
            Some(s) => s,
            None => return Err(last.expect("set on failure")).context("connecting to Cassandra"),
        };
        if let Some(dir) = migrations_dir {
            migrate(&s, dir).await?;
        }
        let q = Arc::new(Prepared::new(&s).await.context("preparing statements")?);
        Ok(Self { s: Arc::new(s), q })
    }

    pub async fn ping(&self) -> Result<()> {
        self.s
            .query_unpaged("SELECT now() FROM system.local", &[])
            .await?;
        Ok(())
    }
}

/// Apply every `*.cql` file in `dir`, in name order. Statements use
/// `IF NOT EXISTS`, so this runs on every start.
pub async fn migrate(s: &Session, dir: &str) -> Result<()> {
    let mut files: Vec<_> = std::fs::read_dir(dir)
        .with_context(|| format!("reading migrations dir {dir}"))?
        .filter_map(|e| e.ok().map(|e| e.path()))
        .filter(|p| p.extension().is_some_and(|x| x == "cql"))
        .collect();
    files.sort();
    for f in files {
        let text = std::fs::read_to_string(&f)?;
        for stmt in split_cql(&text) {
            s.query_unpaged(stmt.as_str(), &[]).await.with_context(|| {
                format!("{}: {}", f.display(), stmt.lines().next().unwrap_or(""))
            })?;
        }
        tracing::info!(file = %f.display(), "migration applied");
    }
    // Schema changes must reach every node before statements are prepared.
    s.await_schema_agreement().await?;
    Ok(())
}

/// Strip `--` comments and split on `;`.
pub fn split_cql(text: &str) -> Vec<String> {
    let cleaned: String = text
        .lines()
        .map(|l| l.split_once("--").map_or(l, |(a, _)| a))
        .collect::<Vec<_>>()
        .join("\n");
    cleaned
        .split(';')
        .map(str::trim)
        .filter(|s| !s.is_empty())
        .map(str::to_owned)
        .collect()
}

#[cfg(test)]
mod tests {
    #[test]
    fn splits_cql() {
        let v = super::split_cql("-- top\nCREATE A (x int, -- note\n y int);\n\nCREATE B;\n");
        assert_eq!(v, vec!["CREATE A (x int, \n y int)", "CREATE B"]);
    }
}
