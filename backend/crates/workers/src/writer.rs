//! Writer: raw telemetry → Cassandra. Then tells the rollup worker which
//! device and times changed.

use crate::Ctx;
use anyhow::Result;
use domain::{Item, Telemetry};
use futures::StreamExt;
use serde::{Deserialize, Serialize};

/// Payload of `nexify.written.<device>`.
#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct Written {
    pub device_id: String,
    pub t: i64,
    pub kind: char,
}

pub async fn run(ctx: Ctx) -> Result<()> {
    let mut msgs = ctx
        .bus
        .consumer(
            domain::subjects::STREAM_TELEMETRY,
            "writer",
            domain::subjects::TELEMETRY_ALL,
        )
        .await?;
    tracing::info!("writer listening");
    while let Some(msg) = msgs.next().await {
        let msg = msg.map_err(|e| anyhow::anyhow!(e))?;
        let tel: Telemetry = match serde_json::from_slice(&msg.payload) {
            Ok(t) => t,
            Err(e) => {
                tracing::warn!(subject = %msg.subject, "dropping unreadable message: {e}");
                msg.ack().await.map_err(|e| anyhow::anyhow!(e))?;
                continue;
            }
        };
        if let Err(e) = handle(&ctx, &tel).await {
            // Leave it un-acked: JetStream redelivers after ack_wait.
            tracing::error!(device = %tel.device_id, "write failed: {e:#}");
            continue;
        }
        msg.ack().await.map_err(|e| anyhow::anyhow!(e))?;
    }
    Ok(())
}

pub async fn handle(ctx: &Ctx, tel: &Telemetry) -> Result<()> {
    let dev = &tel.device_id;
    let kind = match &tel.item {
        Item::Reading(r) => {
            ctx.store.insert_reading(dev, r).await?;
            'r'
        }
        Item::Sweep(s) => {
            ctx.store.insert_sweep(dev, s).await?;
            's'
        }
        Item::Event(e) => {
            ctx.store.insert_event(dev, e).await?;
            if e.kind == "inventory" {
                write_inventory(ctx, dev, e).await?;
            }
            if e.kind == "command" {
                record_command(ctx, dev, e).await?;
            }
            if e.kind == "ota" {
                record_ota(ctx, dev, e).await?;
            }
            if e.kind == "boot"
                && let Some(fw) = &tel.fw
            {
                ctx.store.set_fw(dev, fw).await?;
            }
            'e'
        }
    };
    let w = Written {
        device_id: dev.clone(),
        t: tel.item.t(),
        kind,
    };
    ctx.bus
        .publish(domain::subjects::server_event("written", dev), None, &w)
        .await?;
    Ok(())
}

/// The dock reports what is attached to it:
/// `{"type":"inventory","data":{"items":[{"slot":"ina226","kind":"power","serial":"0x40","status":"ok"}, ...]}}`
async fn write_inventory(ctx: &Ctx, dock: &str, e: &domain::DeviceEvent) -> Result<()> {
    let Some(items) = e.data.get("items").and_then(|v| v.as_array()) else {
        return Ok(());
    };
    let existing = ctx.store.attachments(dock).await?;
    let when = store::ts(e.t);
    for it in items {
        let Some(slot) = it.get("slot").and_then(|v| v.as_str()) else {
            continue;
        };
        let first = existing
            .iter()
            .find(|a| a.slot == slot)
            .and_then(|a| a.first_seen)
            .unwrap_or(when);
        let s = |k: &str| it.get(k).and_then(|v| v.as_str()).map(str::to_owned);
        ctx.store
            .upsert_attachment(&store::AttachmentRow {
                dock_id: dock.to_owned(),
                slot: slot.to_owned(),
                kind: s("kind"),
                serial: s("serial"),
                status: s("status"),
                first_seen: Some(first),
                last_seen: Some(when),
            })
            .await?;
    }
    Ok(())
}

/// The dock reports what it did with a console command:
/// `{"type":"command","data":{"id":"<uuid>","status":"done|failed","result":"..."}}`
async fn record_command(ctx: &Ctx, dock: &str, e: &domain::DeviceEvent) -> Result<()> {
    let s = |k: &str| e.data.get(k).and_then(|v| v.as_str()).unwrap_or("");
    let Ok(id) = uuid::Uuid::parse_str(s("id")) else {
        return Ok(());
    };
    let status = match s("status") {
        "done" => "done",
        "failed" => "failed",
        _ => return Ok(()),
    };
    let result: String = s("result").chars().take(200).collect();
    ctx.store.command_done(dock, id, status, &result).await
}

/// The dock reports on a firmware update:
/// `{"type":"ota","data":{"version":"0.3.0","status":"installed|failed|rolled_back","detail":"..."}}`
/// A failure puts the rollout back to pending (the dock retries on a later
/// upload) until it has failed [`domain::firmware::MAX_ATTEMPTS`] times.
async fn record_ota(ctx: &Ctx, dock: &str, e: &domain::DeviceEvent) -> Result<()> {
    let s = |k: &str| e.data.get(k).and_then(|v| v.as_str()).unwrap_or("");
    let version = s("version");
    let detail: String = s("detail").chars().take(200).collect();
    let detail = (!detail.is_empty()).then_some(detail.as_str());
    match s("status") {
        "installed" => {
            ctx.store
                .rollout_status(dock, version, "installed", detail, false)
                .await?;
        }
        "failed" => {
            let attempts = ctx
                .store
                .rollout(dock)
                .await?
                .filter(|r| r.version == version)
                .map_or(0, |r| r.attempts);
            let next = if attempts + 1 >= domain::firmware::MAX_ATTEMPTS {
                "failed"
            } else {
                "pending"
            };
            ctx.store
                .rollout_status(dock, version, next, detail, true)
                .await?;
        }
        "rolled_back" => {
            ctx.store
                .rollout_status(dock, version, "rolled_back", detail, true)
                .await?;
        }
        _ => {}
    }
    Ok(())
}
