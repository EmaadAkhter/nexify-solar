//! Editing from the console: site details, device names, removing a device,
//! and acknowledging or writing notes on a case. Every change is checked
//! against the caller's org.

use crate::error::{ApiError, ApiResult};
use crate::state::AppState;
use axum::Json;
use axum::extract::{Path, State};
use axum::http::HeaderMap;
use domain::account::Role;
use serde::Deserialize;
use serde_json::{Value, json};

async fn own_site(app: &AppState, org: &str, id: &str) -> ApiResult<store::SiteRow> {
    app.store()
        .site(id)
        .await?
        .filter(|s| s.org_id.as_deref() == Some(org))
        .ok_or_else(|| ApiError::not_found("Site not found."))
}

async fn own_device(app: &AppState, org: &str, id: &str) -> ApiResult<store::DeviceRow> {
    app.store()
        .device(id)
        .await?
        .filter(|d| d.org_id.as_deref() == Some(org))
        .ok_or_else(|| ApiError::not_found("Device not found."))
}

/// Tell open consoles that a site changed (the stream re-sends its summary).
async fn poke(app: &AppState, site_id: &str) {
    if let Ok(devs) = app.store().site_devices(site_id).await
        && let Some(d) = devs.first()
    {
        let _ = app
            .ctx
            .bus
            .notify(
                domain::subjects::live_state(&d.device_id),
                &json!({ "device_id": d.device_id, "edit": true }),
            )
            .await;
    }
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
pub struct SiteEdit {
    name: Option<String>,
    city: Option<String>,
    lat: Option<f64>,
    lon: Option<f64>,
    system_kw: Option<f64>,
    tariff_inr: Option<f64>,
}

fn range(name: &str, v: Option<f64>, lo: f64, hi: f64) -> ApiResult<Option<f64>> {
    match v {
        Some(x) if !(lo..=hi).contains(&x) || !x.is_finite() => Err(ApiError::bad(format!(
            "{name} must be between {lo} and {hi}."
        ))),
        _ => Ok(v),
    }
}

pub async fn patch_site(
    State(app): State<AppState>,
    h: HeaderMap,
    Path(id): Path<String>,
    Json(e): Json<SiteEdit>,
) -> ApiResult<Json<Value>> {
    let p = app.auth_org(&h, Role::Admin).await?;
    let org = p.org.clone();
    let mut site = own_site(&app, &org, &id).await?;
    if let Some(n) = e.name {
        let n = n.trim();
        if n.is_empty() || n.chars().count() > 80 {
            return Err(ApiError::bad("Site name must be 1–80 characters."));
        }
        site.name = Some(n.to_owned());
    }
    if let Some(c) = e.city {
        if c.chars().count() > 60 {
            return Err(ApiError::bad("City must be at most 60 characters."));
        }
        site.city = Some(c.trim().to_owned());
    }
    if let Some(x) = range("Latitude", e.lat, -90.0, 90.0)? {
        site.lat = Some(x);
    }
    if let Some(x) = range("Longitude", e.lon, -180.0, 180.0)? {
        site.lon = Some(x);
    }
    if let Some(x) = range("System size (kW)", e.system_kw, 0.01, 10_000.0)? {
        site.system_kw = Some(x);
    }
    if let Some(x) = range("Tariff (₹/kWh)", e.tariff_inr, 0.0, 100.0)? {
        site.tariff_inr = Some(x);
    }
    app.store().put_site(&site).await?;
    poke(&app, &id).await;
    Ok(Json(json!({ "ok": true, "site": site })))
}

#[derive(Deserialize)]
pub struct DeviceEdit {
    name: String,
}

pub async fn patch_device(
    State(app): State<AppState>,
    h: HeaderMap,
    Path(id): Path<String>,
    Json(e): Json<DeviceEdit>,
) -> ApiResult<Json<Value>> {
    let p = app.auth_org(&h, Role::Admin).await?;
    let org = p.org.clone();
    own_device(&app, &org, &id).await?;
    let name = e.name.trim();
    if name.is_empty() || name.chars().count() > 60 {
        return Err(ApiError::bad("Device name must be 1–60 characters."));
    }
    app.store().rename_device(&id, name).await?;
    app.forget_device(&id).await;
    Ok(Json(json!({ "ok": true })))
}

pub async fn delete_device(
    State(app): State<AppState>,
    h: HeaderMap,
    Path(id): Path<String>,
) -> ApiResult<Json<Value>> {
    let p = app.auth_org(&h, Role::Admin).await?;
    let org = p.org.clone();
    let dev = own_device(&app, &org, &id).await?;
    if !app.store().unclaim_device(&id, &org).await? {
        return Err(ApiError::new(
            axum::http::StatusCode::CONFLICT,
            "The device changed hands meanwhile. Reload and try again.",
        ));
    }
    app.forget_device(&id).await;
    if let Some(site) = dev.site_id {
        poke(&app, &site).await;
    }
    Ok(Json(
        json!({ "ok": true, "note": "Removed. Its data stays; it can be claimed again with a new code." }),
    ))
}

fn case_id(s: &str) -> ApiResult<uuid::Uuid> {
    uuid::Uuid::parse_str(s).map_err(|_| ApiError::bad("Bad case id."))
}

#[derive(Deserialize, Default)]
pub struct Ack {
    #[serde(default)]
    by: Option<String>,
}

pub async fn ack_case(
    State(app): State<AppState>,
    h: HeaderMap,
    Path((site, case)): Path<(String, String)>,
    body: Option<Json<Ack>>,
) -> ApiResult<Json<Value>> {
    let p = app.auth_org(&h, Role::Operator).await?;
    let org = p.org.clone();
    own_site(&app, &org, &site).await?;
    let cid = case_id(&case)?;
    if app.store().case(&site, cid).await?.is_none() {
        return Err(ApiError::not_found("Case not found."));
    }
    let by = p.who(body.map(|b| b.0.by).unwrap_or_default());
    app.store().ack_case(&site, cid, &by).await?;
    Ok(Json(json!({ "ok": true, "by": by })))
}

#[derive(Deserialize)]
pub struct Note {
    text: String,
    #[serde(default)]
    by: Option<String>,
}

pub async fn note_case(
    State(app): State<AppState>,
    h: HeaderMap,
    Path((site, case)): Path<(String, String)>,
    Json(n): Json<Note>,
) -> ApiResult<Json<Value>> {
    let p = app.auth_org(&h, Role::Operator).await?;
    let org = p.org.clone();
    own_site(&app, &org, &site).await?;
    let cid = case_id(&case)?;
    if app.store().case(&site, cid).await?.is_none() {
        return Err(ApiError::not_found("Case not found."));
    }
    let text = n.text.trim();
    if text.is_empty() || text.chars().count() > 1000 {
        return Err(ApiError::bad("A note must be 1–1000 characters."));
    }
    let note = json!({ "t": domain::time::now() * 1000, "by": p.who(n.by), "text": text });
    app.store()
        .add_case_note(&site, cid, &note.to_string())
        .await?;
    Ok(Json(json!({ "ok": true, "note": note })))
}

// ---- Commands: Clean now / Stop ---------------------------------------------------

#[derive(Deserialize)]
pub struct NewCommand {
    kind: String,
    #[serde(default)]
    by: Option<String>,
}

fn command_view(c: &store::CommandRow) -> Value {
    json!({
        "id": c.cmd_id.to_string(),
        "kind": c.kind,
        "status": c.status,
        "by": c.created_by,
        "createdAt": c.created_at.map(|t| t.timestamp_millis()),
        "sentAt": c.sent_at.map(|t| t.timestamp_millis()),
        "doneAt": c.done_at.map(|t| t.timestamp_millis()),
        "result": c.result,
    })
}

/// Queue "clean" or "stop" for a dock. One pending command of a kind at a time.
pub async fn post_command(
    State(app): State<AppState>,
    h: HeaderMap,
    Path(id): Path<String>,
    Json(c): Json<NewCommand>,
) -> ApiResult<Json<Value>> {
    let p = app.auth_org(&h, Role::Operator).await?;
    let org = p.org.clone();
    let dev = own_device(&app, &org, &id).await?;
    if dev.kind.as_deref() != Some("dock") {
        return Err(ApiError::bad("Only a dock takes commands."));
    }
    if !store::COMMAND_KINDS.contains(&c.kind.as_str()) {
        return Err(ApiError::bad("kind must be clean or stop."));
    }
    let now = domain::time::now();
    let pending = app.store().commands(&id, 10).await?.into_iter().find(|x| {
        x.kind.as_deref() == Some(c.kind.as_str())
            && matches!(x.status.as_deref(), Some("queued" | "sent"))
            && x.created_at
                .is_some_and(|t| now - t.timestamp() < store::COMMAND_TTL_S)
    });
    if let Some(p) = pending {
        return Ok(Json(
            json!({ "ok": true, "command": command_view(&p), "already": true }),
        ));
    }
    let row = app
        .store()
        .queue_command(&id, &c.kind, &p.who(c.by))
        .await?;
    // A dock on MQTT hears about it now instead of at its next upload.
    if let Some(m) = &app.mqtt {
        m.poke(&id).await;
    }
    Ok(Json(json!({ "ok": true, "command": command_view(&row) })))
}

pub async fn list_commands(
    State(app): State<AppState>,
    h: HeaderMap,
    Path(id): Path<String>,
) -> ApiResult<Json<Value>> {
    let p = app.auth_org(&h, Role::Viewer).await?;
    let org = p.org.clone();
    own_device(&app, &org, &id).await?;
    let rows = app.store().commands(&id, 8).await?;
    Ok(Json(
        json!({ "commands": rows.iter().map(command_view).collect::<Vec<_>>() }),
    ))
}

pub async fn cancel_command(
    State(app): State<AppState>,
    h: HeaderMap,
    Path((id, cmd)): Path<(String, String)>,
) -> ApiResult<Json<Value>> {
    let p = app.auth_org(&h, Role::Operator).await?;
    let org = p.org.clone();
    own_device(&app, &org, &id).await?;
    let cid = case_id(&cmd)?;
    let Some(c) = app
        .store()
        .commands(&id, 20)
        .await?
        .into_iter()
        .find(|c| c.cmd_id == cid)
    else {
        return Err(ApiError::not_found("Command not found."));
    };
    if c.status.as_deref() != Some("queued") {
        return Err(ApiError::new(
            axum::http::StatusCode::CONFLICT,
            "The dock already has it; send Stop instead.",
        ));
    }
    app.store()
        .command_done(&id, cid, "cancelled", "Cancelled in the console.")
        .await?;
    Ok(Json(json!({ "ok": true })))
}
