//! POST /v1/ingest: the dock uploads a batch here. We authenticate, split
//! the batch into items and put each on JetStream. Nothing touches Cassandra
//! on the write path, so a slow database never makes the dock retry. The
//! reply carries any console commands queued for the dock.

use crate::error::{ApiError, ApiResult};
use crate::state::AppState;
use axum::Json;
use axum::extract::State;
use axum::http::HeaderMap;
use bytes::Bytes;
use domain::{Telemetry, UploadBatch};

const MAX_ITEMS: usize = 500;

pub async fn ingest(
    State(app): State<AppState>,
    headers: HeaderMap,
    body: Bytes,
) -> ApiResult<Json<serde_json::Value>> {
    let dev = app.auth_device(&headers, &body).await?;
    Ok(Json(process(&app, &dev, &body).await?))
}

/// Queue one authenticated upload and build the reply (HTTP and MQTT share it).
pub async fn process(
    app: &AppState,
    dev: &store::DeviceRow,
    body: &[u8],
) -> ApiResult<serde_json::Value> {
    let batch: UploadBatch = serde_json::from_slice(&body)
        .map_err(|e| ApiError::bad(format!("Body is not a batch: {e}")))?;
    let (items, dropped) = batch.parse_items(MAX_ITEMS);
    let rx = domain::time::now();
    let mut msgs = Vec::with_capacity(items.len());
    let (mut r, mut s, mut e) = (0, 0, 0);
    for item in items {
        match item {
            domain::Item::Reading(_) => r += 1,
            domain::Item::Sweep(_) => s += 1,
            domain::Item::Event(_) => e += 1,
        }
        let subject = domain::subjects::for_item(&item, &dev.device_id);
        let id = workers::bus::item_msg_id(&dev.device_id, &item);
        let tel = Telemetry {
            device_id: dev.device_id.clone(),
            fw: batch.fw.clone(),
            rx,
            item,
        };
        msgs.push((
            subject,
            id,
            serde_json::to_vec(&tel).map_err(anyhow::Error::from)?,
        ));
    }
    let dupes = app.ctx.bus.publish_many(msgs).await?;
    // Commands from the console ride back on the reply, so the dock needs no
    // open connection: it acts within one upload interval.
    let commands: Vec<serde_json::Value> = match app.store().take_commands(&dev.device_id).await {
        Ok(cs) => cs
            .iter()
            .map(|c| serde_json::json!({ "id": c.cmd_id.to_string(), "kind": c.kind }))
            .collect(),
        Err(e) => {
            tracing::warn!(device = %dev.device_id, "commands unavailable: {e:#}");
            vec![]
        }
    };
    // A firmware update waiting for this dock, if any (see routes/firmware.rs).
    let ota = super::firmware::offer(app, dev, batch.fw.as_deref()).await;
    Ok(serde_json::json!({
        "commands": commands,
        "ota": ota,
        "ok": true, "readings": r, "sweeps": s, "events": e, "dropped": dropped, "duplicates": dupes,
        // The dock uses this to correct its clock if NTP is unreachable.
        "server_time": rx,
    }))
}
