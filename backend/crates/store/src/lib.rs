//! CockroachDB access (Postgres wire protocol, via sqlx). Every write is an
//! idempotent upsert, so the workers can safely re-process a JetStream
//! message. Schema: `migrations/*.sql`.

mod accounts;
mod alerts;
mod commands;
mod firmware;
mod registry;
mod rows;
mod telemetry;

pub use accounts::*;
pub use alerts::{AlertLogRow, AlertSettingsRow};
pub use commands::{COMMAND_KINDS, COMMAND_TTL_S, new_timeuuid};
pub use firmware::{ReleaseRow, RolloutRow};
pub use registry::ClaimResult;
pub use rows::*;
pub use telemetry::event_uuid;

use anyhow::{Context, Result};
use sqlx::postgres::{PgConnectOptions, PgPoolOptions};
use sqlx::{ConnectOptions, PgPool};
use std::str::FromStr;
use std::time::Duration;

#[derive(Clone)]
pub struct Store {
    pub(crate) db: PgPool,
}

impl Store {
    /// Connect to `url` (postgresql://…), retrying while the database boots,
    /// then apply the migrations in `migrations_dir` if given.
    pub async fn connect(url: &str, migrations_dir: Option<&str>) -> Result<Self> {
        let opts = PgConnectOptions::from_str(url)
            .context("DATABASE_URL is not a valid postgresql:// URL")?
            .application_name("nexify")
            .log_slow_statements(tracing::log::LevelFilter::Warn, Duration::from_secs(2));
        let max = std::env::var("DB_POOL")
            .ok()
            .and_then(|v| v.parse().ok())
            .unwrap_or(10);
        let mut last = None;
        for attempt in 0..30 {
            match PgPoolOptions::new()
                .max_connections(max)
                .acquire_timeout(Duration::from_secs(10))
                .connect_with(opts.clone())
                .await
            {
                Ok(db) => {
                    let st = Self { db };
                    if let Some(dir) = migrations_dir {
                        st.migrate(dir).await?;
                    }
                    return Ok(st);
                }
                Err(e) => {
                    tracing::warn!(attempt, "database not ready: {e}");
                    last = Some(e);
                    tokio::time::sleep(Duration::from_secs(2)).await;
                }
            }
        }
        Err(last.expect("set on failure")).context("connecting to the database")
    }

    pub async fn ping(&self) -> Result<()> {
        sqlx::query("SELECT 1").execute(&self.db).await?;
        Ok(())
    }

    /// Apply every `*.sql` file in `dir`, in name order. Statements are
    /// idempotent (`IF NOT EXISTS`), so this runs on every start.
    pub async fn migrate(&self, dir: &str) -> Result<()> {
        let mut files: Vec<_> = std::fs::read_dir(dir)
            .with_context(|| format!("reading migrations dir {dir}"))?
            .filter_map(|e| e.ok().map(|e| e.path()))
            .filter(|p| p.extension().is_some_and(|x| x == "sql"))
            .collect();
        files.sort();
        for f in files {
            let text = std::fs::read_to_string(&f)?;
            for stmt in split_sql(&text) {
                sqlx::raw_sql(&stmt)
                    .execute(&self.db)
                    .await
                    .with_context(|| {
                        format!("{}: {}", f.display(), stmt.lines().next().unwrap_or(""))
                    })?;
            }
            tracing::info!(file = %f.display(), "migration applied");
        }
        Ok(())
    }
}

/// Strip `--` comments and split on `;`.
pub fn split_sql(text: &str) -> Vec<String> {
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
    fn splits_sql() {
        let v = super::split_sql("-- top\nCREATE A (x int, -- note\n y int);\n\nCREATE B;\n");
        assert_eq!(v, vec!["CREATE A (x int, \n y int)", "CREATE B"]);
    }
}
