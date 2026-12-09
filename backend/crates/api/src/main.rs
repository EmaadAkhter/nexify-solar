//! Nexify API: one binary that serves HTTP and runs the event workers.
//!
//!   ROLE=all (default) | api | workers
//!
//! Environment: CASSANDRA_NODES, NATS_URL, BIND, DEVICE_MASTER_KEY,
//! PROVISION_TOKEN, CONSOLE_TOKEN + CONSOLE_ORG (bootstrap token),
//! CONSOLE_URL (for claim QR links), TZ_OFFSET_MIN, MIGRATIONS_DIR,
//! SIMULATOR=on (simulated docks for the demo sites, in CONSOLE_ORG).

mod error;
mod routes;
mod state;
mod views;

use anyhow::{Context, Result};
use std::sync::Arc;

#[tokio::main]
async fn main() -> Result<()> {
    tracing_subscriber::fmt()
        .with_env_filter(
            tracing_subscriber::EnvFilter::try_from_default_env().unwrap_or_else(|_| "info".into()),
        )
        .init();

    let env = |k: &str, d: &str| std::env::var(k).unwrap_or_else(|_| d.to_owned());
    let role = env("ROLE", "all");
    let nodes: Vec<String> = std::env::var("CASSANDRA_NODES")
        .or_else(|_| std::env::var("SCYLLA_NODES"))
        .unwrap_or_else(|_| "127.0.0.1:9042".to_owned())
        .split(',')
        .map(str::to_owned)
        .collect();
    let migrations = std::env::var("MIGRATIONS_DIR").ok();
    let settings = Arc::new(workers::Settings {
        tz_offset_min: env("TZ_OFFSET_MIN", "330")
            .parse()
            .context("TZ_OFFSET_MIN")?,
        sample_s: env("SAMPLE_S", "10").parse().context("SAMPLE_S")?,
        simulator: matches!(env("SIMULATOR", "off").as_str(), "on" | "1" | "true"),
        sim_org: std::env::var("CONSOLE_ORG").ok().filter(|s| !s.is_empty()),
        ..Default::default()
    });

    let store = store::Store::connect(&nodes, migrations.as_deref()).await?;
    let bus = workers::bus::Bus::connect(&env("NATS_URL", "nats://127.0.0.1:4222")).await?;
    tracing::info!("connected to Cassandra and NATS");

    let ctx = workers::Ctx {
        store: store.clone(),
        bus: bus.clone(),
        settings: settings.clone(),
    };
    if role == "all" || role == "workers" {
        workers::spawn_all(ctx.clone());
    }
    if role == "workers" {
        tokio::signal::ctrl_c().await?;
        return Ok(());
    }

    let master = std::env::var("DEVICE_MASTER_KEY")
        .context("DEVICE_MASTER_KEY must be set (any long random string)")?;
    if master.len() < 16 {
        anyhow::bail!("DEVICE_MASTER_KEY is too short: use at least 16 characters");
    }
    // Bootstrap: make sure the console token in the environment works.
    if let (Ok(tok), Ok(org)) = (std::env::var("CONSOLE_TOKEN"), std::env::var("CONSOLE_ORG")) {
        store.ensure_org(&org, &org).await?;
        store.put_token(&tok, &org, "bootstrap").await?;
    }
    let app = state::AppState::new(
        ctx,
        master.into_bytes(),
        std::env::var("PROVISION_TOKEN").ok(),
        env("CONSOLE_URL", "http://localhost:3000"),
    );
    let bind = env("BIND", "0.0.0.0:8080");
    let listener = tokio::net::TcpListener::bind(&bind).await?;
    tracing::info!(%bind, "listening");
    axum::serve(listener, routes::router(app))
        .with_graceful_shutdown(shutdown())
        .await?;
    Ok(())
}

async fn shutdown() {
    let _ = tokio::signal::ctrl_c().await;
    tracing::info!("shutting down");
}
