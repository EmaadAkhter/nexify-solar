//! POST /v1/ingest: the dock uploads a batch here. We authenticate, split
//! the batch into items and put each on JetStream. Nothing touches Cassandra
//! on this path, so a slow database never makes the dock retry.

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
    Ok(Json(serde_json::json!({
        "ok": true, "readings": r, "sweeps": s, "events": e, "dropped": dropped, "duplicates": dupes,
        // The dock uses this to correct its clock if NTP is unreachable.
        "server_time": rx,
    })))
}
