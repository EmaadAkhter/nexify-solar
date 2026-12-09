//! Nexify API: one binary that serves HTTP and runs the event workers.
//!
//!   ROLE=all (default) | api | workers
//!
//! Environment: DATABASE_URL (CockroachDB / Postgres), NATS_URL, BIND, DEVICE_MASTER_KEY,
//! PROVISION_TOKEN, CONSOLE_TOKEN + CONSOLE_ORG (bootstrap token),
//! CONSOLE_URL (for claim QR links), TZ_OFFSET_MIN, MIGRATIONS_DIR,
//! SIMULATOR=on (simulated docks for the demo sites, in CONSOLE_ORG),
//! DEMO_EMAIL + DEMO_PASSWORD (a shared login that owns CONSOLE_ORG, the demo fleet), SAMPLE_S (simulator
//! sample period), ROLLUP_FLUSH_MS (how often rollups are written).

mod error;
mod mqtt;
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
    let db_url = env(
        "DATABASE_URL",
        "postgresql://root@127.0.0.1:26257/nexify?sslmode=disable",
    );
    let migrations = std::env::var("MIGRATIONS_DIR").ok();
    let settings = Arc::new(workers::Settings {
        tz_offset_min: env("TZ_OFFSET_MIN", "330")
            .parse()
            .context("TZ_OFFSET_MIN")?,
        sample_s: env("SAMPLE_S", "10").parse().context("SAMPLE_S")?,
        flush_ms: env("ROLLUP_FLUSH_MS", "3000")
            .parse()
            .context("ROLLUP_FLUSH_MS")?,
        simulator: matches!(env("SIMULATOR", "off").as_str(), "on" | "1" | "true"),
        sim_org: std::env::var("CONSOLE_ORG").ok().filter(|s| !s.is_empty()),
    });

    let store = store::Store::connect(&db_url, migrations.as_deref()).await?;
    let bus = workers::bus::Bus::connect(&env("NATS_URL", "nats://127.0.0.1:4222")).await?;
    tracing::info!("connected to the database and NATS");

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
    // The demo account: one shared login that owns the demo fleet (CONSOLE_ORG).
    // Its password is reset to DEMO_PASSWORD on every start and can't be changed
    // in the console, so nobody can lock the others out.
    let demo_email = std::env::var("DEMO_EMAIL")
        .ok()
        .and_then(|e| domain::account::normalise_email(&e));
    if let (Some(email), Ok(pw), Ok(org)) = (
        demo_email.clone(),
        std::env::var("DEMO_PASSWORD"),
        std::env::var("CONSOLE_ORG"),
    ) && !pw.is_empty()
    {
        store.ensure_org(&org, "Nexify demo fleet").await?;
        if store.org_name(&org).await?.as_deref() == Some(org.as_str()) {
            store.rename_org(&org, "Nexify demo fleet").await?;
        }
        let hash = tokio::task::spawn_blocking(move || domain::account::hash_password(&pw)).await?;
        let id = match store.user_by_email(&email).await? {
            Some(u) => {
                store.set_password(u.user_id, &hash).await?;
                u.user_id
            }
            None => store
                .create_user(&email, "Demo account", &hash)
                .await?
                .context("demo account email taken during start")?,
        };
        store.put_member(&org, id, "owner").await?;
        tracing::info!(%email, %org, "demo account ready");
    }
    let mut app = state::AppState::new(
        ctx,
        master.into_bytes(),
        std::env::var("PROVISION_TOKEN").ok(),
        env("CONSOLE_URL", "http://localhost:3000"),
        demo_email,
    );
    // MQTT over TLS (optional): docks hold a connection to a broker; this
    // bridge answers their uploads there and pushes console commands at once.
    // ring, like sqlx and reqwest here: no C toolchain (aws-lc) in the build.
    #[allow(deprecated)]
    let _ = rustls::crypto::ring::default_provider().install_default();
    if let Some((m, events)) = mqtt::Mqtt::from_env()? {
        tracing::info!(
            broker = %m.url.host, certs = m.ca.is_some(), "mqtt bridge on"
        );
        app.mqtt = Some(std::sync::Arc::new(m));
        tokio::spawn(mqtt::run(app.clone(), events));
    }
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
