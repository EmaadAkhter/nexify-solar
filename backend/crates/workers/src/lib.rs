//! Event-driven workers. Each one is a durable JetStream pull consumer, so a
//! restart resumes where it stopped and a crash mid-message redelivers it.
//!
//! ```text
//!  dock ──POST──▶ api /v1/ingest ──▶ telemetry.{reading,sweep,event}.<dev>   (stream TELEMETRY)
//!                                       │
//!                         writer ◀──────┘  writes raw rows to Cassandra
//!                            │  nexify.written.<dev>                         (stream NEXIFY)
//!                         rollup ◀──┘     15-min river, hourly loss, device state
//!                            │  nexify.state.<dev>  ──▶ api SSE /v1/stream
//!                         cases  ◀── telemetry.event.<dev>   case files per site
//!                            │  nexify.alert.<dev>
//!                         alerts ◀──┘     email / SMS / WhatsApp to the org
//! ```

pub mod alerts;
pub mod bus;
pub mod cases;
pub mod rollup;
pub mod sim;
pub mod solar;
pub mod writer;

use std::sync::Arc;

#[derive(Clone, Debug)]
pub struct Settings {
    /// Site-local offset from UTC in minutes (India: 330). "Today" for the
    /// energy totals and the sun clock is counted in this zone.
    pub tz_offset_min: i64,
    /// Seconds between readings on the dock (firmware RECORD_INTERVAL).
    pub sample_s: i64,
    /// How often the rollup worker flushes dirty buckets.
    pub flush_ms: u64,
    /// Run simulated docks for the demo sites (SIMULATOR=on).
    pub simulator: bool,
    /// Org the demo sites belong to (CONSOLE_ORG).
    pub sim_org: Option<String>,
}

impl Default for Settings {
    fn default() -> Self {
        Self {
            tz_offset_min: 330,
            sample_s: 10,
            flush_ms: 3000,
            simulator: false,
            sim_org: None,
        }
    }
}

impl Settings {
    /// Start of the local day containing `t`, as unix seconds.
    pub fn local_day_start(&self, t: i64) -> i64 {
        let off = self.tz_offset_min * 60;
        (t + off).div_euclid(86400) * 86400 - off
    }
}

#[derive(Clone)]
pub struct Ctx {
    pub store: store::Store,
    pub bus: bus::Bus,
    pub settings: Arc<Settings>,
}

/// Start every worker on the current runtime. Each restarts itself after an
/// error with a short back-off, so one bad message cannot stop the pipeline.
pub fn spawn_all(ctx: Ctx) {
    spawn_supervised("writer", ctx.clone(), |c| Box::pin(writer::run(c)));
    spawn_supervised("rollup", ctx.clone(), |c| Box::pin(rollup::run(c)));
    if ctx.settings.simulator {
        spawn_supervised("simulator", ctx.clone(), |c| Box::pin(sim::run(c)));
    }
    spawn_supervised("alerts", ctx.clone(), |c| Box::pin(alerts::run(c)));
    spawn_supervised("cases", ctx, |c| Box::pin(cases::run(c)));
}

type BoxFut = std::pin::Pin<Box<dyn std::future::Future<Output = anyhow::Result<()>> + Send>>;

fn spawn_supervised(name: &'static str, ctx: Ctx, f: fn(Ctx) -> BoxFut) {
    tokio::spawn(async move {
        let mut backoff = 1u64;
        loop {
            match f(ctx.clone()).await {
                Ok(()) => tracing::warn!(worker = name, "stopped; restarting"),
                Err(e) => tracing::error!(worker = name, "failed: {e:#}; restarting in {backoff}s"),
            }
            tokio::time::sleep(std::time::Duration::from_secs(backoff)).await;
            backoff = (backoff * 2).min(30);
        }
    });
}
