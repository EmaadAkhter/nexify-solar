//! Over-the-air updates.
//!
//!   POST   /v1/firmware/{kind}/{version}   upload a build (provisioning token; body = firmware.bin)
//!   DELETE /v1/firmware/{kind}/{version}   remove a build (provisioning token)
//!   GET    /v1/firmware                    builds + this org's rollouts (console)
//!   POST   /v1/devices/{id}/firmware       {"version"}: update one device (admin)
//!   DELETE /v1/devices/{id}/firmware       cancel it (admin)
//!   GET    /v1/device/firmware/{version}   the dock downloads the image (signed, empty body)
//!
//! The dock hears about a rollout in its upload reply ([`offer`]) and reports
//! back with `ota` events; the writer worker moves the rollout's status.

use crate::error::{ApiError, ApiResult};
use crate::state::AppState;
use axum::Json;
use axum::body::Body;
use axum::extract::{Path, Query, State};
use axum::http::{HeaderMap, HeaderValue, header};
use axum::response::Response;
use bytes::Bytes;
use domain::account::Role;
use domain::firmware as fw;
use serde::Deserialize;
use serde_json::{Value, json};

fn release_view(r: &store::ReleaseRow) -> Value {
    json!({
        "kind": r.kind, "version": r.version, "size": r.size, "sha256": r.sha256,
        "notes": r.notes, "uploadedBy": r.uploaded_by, "createdAt": r.created_at.timestamp(),
    })
}

pub fn rollout_view(r: &store::RolloutRow) -> Value {
    json!({
        "deviceId": r.device_id, "version": r.version, "from": r.from_version,
        "status": r.status, "detail": r.detail, "by": r.requested_by,
        "attempts": r.attempts, "createdAt": r.created_at.timestamp(),
        "updatedAt": r.updated_at.timestamp(),
    })
}

fn check_kind_version(kind: &str, version: &str) -> ApiResult<()> {
    if !fw::KINDS.contains(&kind) {
        return Err(ApiError::bad(
            "kind must be dock (the control box is updated over USB).",
        ));
    }
    if !fw::valid_version(version) {
        return Err(ApiError::bad(
            "version must look like 1.2.3 (optionally 1.2.3-rc1).",
        ));
    }
    Ok(())
}

#[derive(Deserialize)]
pub struct UploadQuery {
    notes: Option<String>,
    by: Option<String>,
}

pub async fn upload(
    State(app): State<AppState>,
    h: HeaderMap,
    Path((kind, version)): Path<(String, String)>,
    Query(q): Query<UploadQuery>,
    body: Bytes,
) -> ApiResult<Json<Value>> {
    app.auth_provision(&h)?;
    check_kind_version(&kind, &version)?;
    fw::check_image(&body).map_err(ApiError::bad)?;
    let notes = q
        .notes
        .map(|n| n.trim().chars().take(500).collect::<String>())
        .filter(|n| !n.is_empty());
    let by =
        q.by.map(|b| b.trim().chars().take(40).collect::<String>())
            .filter(|b| !b.is_empty())
            .unwrap_or_else(|| "release script".into());
    let sha = fw::sha256_hex(&body);
    let row = app
        .store()
        .put_release(&kind, &version, &body, &sha, notes.as_deref(), &by)
        .await?;
    tracing::info!(%kind, %version, size = body.len(), "firmware uploaded");
    Ok(Json(json!({ "ok": true, "release": release_view(&row) })))
}

pub async fn remove(
    State(app): State<AppState>,
    h: HeaderMap,
    Path((kind, version)): Path<(String, String)>,
) -> ApiResult<Json<Value>> {
    app.auth_provision(&h)?;
    check_kind_version(&kind, &version)?;
    app.store().delete_release(&kind, &version).await?;
    Ok(Json(json!({ "ok": true })))
}

pub async fn list(State(app): State<AppState>, h: HeaderMap) -> ApiResult<Json<Value>> {
    let p = app.auth_org(&h, Role::Viewer).await?;
    let releases = app.store().releases().await?;
    let rollouts = app.store().org_rollouts(&p.org).await?;
    let mut devices = Vec::new();
    for d in app.store().org_devices(&p.org).await? {
        let seen = app
            .store()
            .state(&d.device_id)
            .await
            .ok()
            .flatten()
            .and_then(|s| s.last_seen)
            .map(|t| t.timestamp());
        devices.push(json!({
            "id": d.device_id, "kind": d.kind, "name": d.name, "siteId": d.site_id,
            "fw": d.fw, "simulated": d.device_id.starts_with("sim-"), "lastSeen": seen,
        }));
    }
    Ok(Json(json!({
        "devices": devices,
        "releases": releases.iter().map(release_view).collect::<Vec<_>>(),
        "rollouts": rollouts.iter().map(rollout_view).collect::<Vec<_>>(),
    })))
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Target {
    version: String,
    by: Option<String>,
}

async fn org_device(app: &AppState, org: &str, id: &str) -> ApiResult<store::DeviceRow> {
    app.store()
        .device(id)
        .await?
        .filter(|d| d.org_id.as_deref() == Some(org))
        .ok_or_else(|| ApiError::not_found("Device not found."))
}

pub async fn start(
    State(app): State<AppState>,
    h: HeaderMap,
    Path(id): Path<String>,
    Json(t): Json<Target>,
) -> ApiResult<Json<Value>> {
    let p = app.auth_org(&h, Role::Admin).await?;
    let dev = org_device(&app, &p.org, &id).await?;
    if id.starts_with("sim-") {
        return Err(ApiError::bad(
            "Simulated docks can't be updated: they have no firmware.",
        ));
    }
    let kind = dev.kind.clone().unwrap_or_else(|| "dock".into());
    let rel = app
        .store()
        .release(&kind, &t.version)
        .await?
        .ok_or_else(|| ApiError::not_found(format!("No {kind} build {} uploaded.", t.version)))?;
    let current = app.store().rollout(&id).await?;
    if let Some(r) = current
        .as_ref()
        .filter(|r| r.version == rel.version && fw::ACTIVE.contains(&r.status.as_str()))
    {
        return Ok(Json(
            json!({ "ok": true, "rollout": rollout_view(r), "already": true }),
        ));
    }
    let done_on_it = current
        .as_ref()
        .is_some_and(|r| r.version == rel.version && r.status == "done");
    if done_on_it || dev.fw.as_deref() == Some(rel.version.as_str()) {
        return Err(ApiError::bad(format!(
            "This {kind} already runs {}.",
            rel.version
        )));
    }
    let row = app
        .store()
        .set_rollout(&id, &rel.version, dev.fw.as_deref(), &p.who(t.by))
        .await?;
    Ok(Json(json!({ "ok": true, "rollout": rollout_view(&row) })))
}

pub async fn cancel(
    State(app): State<AppState>,
    h: HeaderMap,
    Path(id): Path<String>,
) -> ApiResult<Json<Value>> {
    let p = app.auth_org(&h, Role::Admin).await?;
    org_device(&app, &p.org, &id).await?;
    let Some(r) = app.store().rollout(&id).await? else {
        return Err(ApiError::not_found("No update for this device."));
    };
    if r.status == "installed" {
        return Err(ApiError::bad(
            "The dock has already installed it; it can't be cancelled now.",
        ));
    }
    app.store()
        .rollout_status(&id, &r.version, "cancelled", None, false)
        .await?;
    Ok(Json(json!({ "ok": true })))
}

/// What the upload reply says about firmware, if anything. Also notices a
/// dock that came back on the target version and marks the rollout done.
pub async fn offer(app: &AppState, dev: &store::DeviceRow, running: Option<&str>) -> Value {
    let Ok(Some(r)) = app.store().rollout(&dev.device_id).await else {
        return Value::Null;
    };
    if !fw::ACTIVE.contains(&r.status.as_str()) {
        return Value::Null;
    }
    if running == Some(r.version.as_str()) {
        let _ = app
            .store()
            .rollout_status(
                &dev.device_id,
                &r.version,
                "done",
                Some("Running the new build."),
                false,
            )
            .await;
        return Value::Null;
    }
    // Installed but the dock reports the old version: it rolled back.
    if r.status == "installed" {
        let _ = app
            .store()
            .rollout_status(
                &dev.device_id,
                &r.version,
                "rolled_back",
                Some("The dock came back on its old build."),
                true,
            )
            .await;
        return Value::Null;
    }
    if r.attempts >= fw::MAX_ATTEMPTS {
        return Value::Null;
    }
    let kind = dev.kind.as_deref().unwrap_or("dock");
    match app.store().release(kind, &r.version).await {
        Ok(Some(rel)) => json!({
            "version": rel.version, "size": rel.size, "sha256": rel.sha256,
            "path": format!("/v1/device/firmware/{}", rel.version),
        }),
        _ => Value::Null,
    }
}

/// The dock fetches the image: signed like an upload, over an empty body.
pub async fn download(
    State(app): State<AppState>,
    h: HeaderMap,
    Path(version): Path<String>,
) -> ApiResult<Response> {
    let dev = app.auth_device(&h, b"").await?;
    if !fw::valid_version(&version) {
        return Err(ApiError::bad("Bad version."));
    }
    let r = app
        .store()
        .rollout(&dev.device_id)
        .await?
        .filter(|r| r.version == version && fw::ACTIVE.contains(&r.status.as_str()))
        .ok_or_else(|| ApiError::not_found("No update is waiting for this device."))?;
    let kind = dev.kind.as_deref().unwrap_or("dock");
    let rel = app
        .store()
        .release(kind, &r.version)
        .await?
        .ok_or_else(|| ApiError::not_found("That build was removed."))?;
    let image = app.store().release_image(kind, &r.version).await?;
    if image.len() as i64 != rel.size || fw::sha256_hex(&image) != rel.sha256 {
        tracing::error!(device = %dev.device_id, version = %r.version, "stored image is corrupt");
        return Err(ApiError::new(
            axum::http::StatusCode::INTERNAL_SERVER_ERROR,
            "The stored image is damaged; upload it again.",
        ));
    }
    app.store()
        .rollout_status(&dev.device_id, &r.version, "downloading", None, false)
        .await?;
    let mut resp = Response::new(Body::from(image));
    let hs = resp.headers_mut();
    hs.insert(
        header::CONTENT_TYPE,
        HeaderValue::from_static("application/octet-stream"),
    );
    if let Ok(v) = HeaderValue::from_str(&rel.sha256) {
        hs.insert("x-sha256", v);
    }
    Ok(resp)
}
