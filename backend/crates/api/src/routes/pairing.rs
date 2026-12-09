//! Device lifecycle: provision (factory) → claim code (device) → claim (console).
//!
//! 1. At flashing, `POST /v1/provision {device_id, kind}` with the provisioning
//!    token registers the device and returns its key. The flashing script
//!    writes the key into the dock's NVS. The key is never stored server-side;
//!    it is re-derived from DEVICE_MASTER_KEY.
//! 2. On site, the control box asks the dock for a claim code; the dock calls
//!    `POST /v1/device/claim-code` (signed). The box shows the code and a QR.
//! 3. In the console, a signed-in admin of an org scans or types the code and
//!    picks a site: `POST /v1/claim {code, siteId | site, name}`. The device
//!    joins that person's org (the `x-org` they are working in) and records
//!    who added it.

use crate::error::{ApiError, ApiResult};
use crate::state::AppState;
use axum::Json;
use axum::extract::{Path, State};
use axum::http::{HeaderMap, StatusCode};
use bytes::Bytes;
use domain::account::Role;
use serde::Deserialize;
use serde_json::{Value, json};

#[derive(Deserialize)]
pub struct ProvisionReq {
    device_id: String,
    #[serde(default = "dock")]
    kind: String,
}
fn dock() -> String {
    "dock".into()
}

pub async fn provision(
    State(app): State<AppState>,
    h: HeaderMap,
    Json(req): Json<ProvisionReq>,
) -> ApiResult<(StatusCode, Json<Value>)> {
    app.auth_provision(&h)?;
    if !domain::auth::valid_device_id(&req.device_id) {
        return Err(ApiError::bad(
            "device_id must be 3–48 characters of letters, digits, '-' or '_'.",
        ));
    }
    if !["dock", "box", "node"].contains(&req.kind.as_str()) {
        return Err(ApiError::bad("kind must be dock, box or node."));
    }
    let created = app
        .store()
        .register_device(&req.device_id, &req.kind, 1)
        .await?;
    let dev = app
        .store()
        .device(&req.device_id)
        .await?
        .ok_or_else(|| anyhow::anyhow!("device vanished"))?;
    if !created && dev.org_id.is_some() {
        // A claimed device's key is only handed out again by revoking it first.
        return Err(ApiError::new(
            StatusCode::CONFLICT,
            "Device is already registered and claimed.",
        ));
    }
    let key = app.device_key(&dev);
    let code = if created {
        StatusCode::CREATED
    } else {
        StatusCode::OK
    };
    Ok((
        code,
        Json(
            json!({ "device_id": dev.device_id, "kind": dev.kind, "key": key, "key_ver": dev.key_ver }),
        ),
    ))
}

/// The device asks who it is and whether it is claimed yet (shown on the box).
pub async fn whoami(
    State(app): State<AppState>,
    h: HeaderMap,
    body: Bytes,
) -> ApiResult<Json<Value>> {
    let dev = app.auth_device(&h, &body).await?;
    let site = match &dev.site_id {
        Some(s) => app.store().site(s).await?.and_then(|s| s.name),
        None => None,
    };
    let org = match &dev.org_id {
        Some(o) => app.store().org_name(o).await?,
        None => None,
    };
    Ok(Json(json!({
        "device_id": dev.device_id, "claimed": dev.org_id.is_some(), "site": site, "name": dev.name, "org": org,
        "server_time": domain::time::now(),
        // The dock asks for an MQTT certificate when this is true (POST /v1/device/mqtt).
        "mqtt": app.mqtt.as_ref().is_some_and(|m| m.ca.is_some()),
    })))
}

pub async fn claim_code(
    State(app): State<AppState>,
    h: HeaderMap,
    body: Bytes,
) -> ApiResult<Json<Value>> {
    let dev = app.auth_device(&h, &body).await?;
    if dev.org_id.is_some() {
        return Err(ApiError::new(
            StatusCode::CONFLICT,
            "Already claimed. Remove it from its site in the console first.",
        ));
    }
    for _ in 0..5 {
        let code = domain::auth::new_claim_code();
        if app.store().put_claim_code(&code, &dev.device_id).await? {
            let url = format!("{}/console/add?code={}", app.console_url, code);
            return Ok(Json(json!({ "code": code, "expires_in": 900, "url": url })));
        }
    }
    Err(anyhow::anyhow!("could not allocate a unique claim code").into())
}

/// Console: look a code up before claiming, to show which device it is.
pub async fn peek(
    State(app): State<AppState>,
    h: HeaderMap,
    Path(code): Path<String>,
) -> ApiResult<Json<Value>> {
    app.auth_org(&h, Role::Admin).await?;
    let code = domain::auth::normalise_claim_code(&code)
        .ok_or_else(|| ApiError::bad("That does not look like a claim code."))?;
    let dev_id = app
        .store()
        .claim_code_device(&code)
        .await?
        .ok_or_else(|| ApiError::not_found("Code not found or expired."))?;
    let dev = app
        .store()
        .device(&dev_id)
        .await?
        .ok_or_else(|| ApiError::not_found("Device not found."))?;
    let state = app.store().state(&dev_id).await?;
    Ok(Json(json!({
        "code": code, "deviceId": dev.device_id, "kind": dev.kind, "fw": dev.fw,
        "lastSeen": state.and_then(|s| s.last_seen).map(|t| t.timestamp_millis()),
    })))
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct ClaimReq {
    code: String,
    site_id: Option<String>,
    site: Option<NewSite>,
    #[serde(default)]
    name: String,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct NewSite {
    pub name: String,
    #[serde(default)]
    pub city: String,
    pub lat: Option<f64>,
    pub lon: Option<f64>,
    pub system_kw: Option<f64>,
    pub tariff_inr: Option<f64>,
}

pub async fn claim(
    State(app): State<AppState>,
    h: HeaderMap,
    Json(req): Json<ClaimReq>,
) -> ApiResult<Json<Value>> {
    let p = app.auth_org(&h, Role::Admin).await?;
    let org = p.org.clone();
    let code = domain::auth::normalise_claim_code(&req.code)
        .ok_or_else(|| ApiError::bad("That does not look like a claim code."))?;
    let dev_id = app
        .store()
        .claim_code_device(&code)
        .await?
        .ok_or_else(|| ApiError::not_found("Code not found or expired."))?;

    let site_id = match (req.site_id, req.site) {
        (Some(id), _) => {
            let s = app
                .store()
                .site(&id)
                .await?
                .ok_or_else(|| ApiError::not_found("Site not found."))?;
            if s.org_id.as_deref() != Some(org.as_str()) {
                return Err(ApiError::not_found("Site not found."));
            }
            id
        }
        (None, Some(ns)) => super::sites::insert_site(&app, &org, ns).await?,
        (None, None) => return Err(ApiError::bad("Give siteId or a new site.")),
    };
    let name = if req.name.trim().is_empty() {
        dev_id.clone()
    } else {
        req.name.trim().to_owned()
    };
    match app
        .store()
        .claim_device(&dev_id, &org, &site_id, &name, &p.who(None))
        .await?
    {
        store::ClaimResult::Claimed => {}
        store::ClaimResult::AlreadyClaimed(_) => {
            return Err(ApiError::new(
                StatusCode::CONFLICT,
                "Device is already claimed.",
            ));
        }
        store::ClaimResult::UnknownDevice => return Err(ApiError::not_found("Device not found.")),
    }
    app.store().delete_claim_code(&code).await?;
    app.forget_device(&dev_id).await;
    let ev = domain::ServerEvent::DeviceClaimed {
        device_id: dev_id.clone(),
        org_id: org,
        site_id: site_id.clone(),
        at: domain::time::now(),
    };
    app.ctx
        .bus
        .publish(
            domain::subjects::server_event("claimed", &dev_id),
            None,
            &ev,
        )
        .await?;
    Ok(Json(
        json!({ "ok": true, "deviceId": dev_id, "siteId": site_id }),
    ))
}

#[derive(serde::Deserialize, Default)]
pub struct MqttReq {
    /// PEM certificate signing request made on the dock. Without one the
    /// server makes the key too (for bench tools; docks always send a CSR).
    csr: Option<String>,
}

/// A dock's MQTT settings and its own client certificate (CN = device id).
pub async fn mqtt_cert(
    State(app): State<AppState>,
    h: HeaderMap,
    body: Bytes,
) -> ApiResult<Json<Value>> {
    let dev = app.auth_device(&h, &body).await?;
    let Some(m) = app.mqtt.as_ref() else {
        return Err(ApiError::not_found("MQTT is not set up on this server."));
    };
    let Some(ca) = m.ca.as_ref() else {
        return Err(ApiError::not_found(
            "This server has no MQTT certificate authority (MQTT_CA_CERT/MQTT_CA_KEY).",
        ));
    };
    let req: MqttReq = if body.is_empty() || body.as_ref() == b"{}" {
        MqttReq::default()
    } else {
        serde_json::from_slice(&body).map_err(|e| ApiError::bad(format!("Body: {e}")))?
    };
    let (cert, key) = match req.csr.as_deref() {
        Some(csr) => (
            ca.sign_csr(&dev.device_id, csr)
                .map_err(|e| ApiError::bad(format!("CSR rejected: {e:#}")))?,
            None,
        ),
        None => {
            let (c, k) = ca.issue(&dev.device_id)?;
            (c, Some(k))
        }
    };
    tracing::info!(device = %dev.device_id, csr = req.csr.is_some(), "issued an MQTT certificate");
    Ok(Json(json!({
        "url": m.device_url,
        "ca": m.server_ca,
        "cert": cert,
        "key": key,
        "up": crate::mqtt::up(&dev.device_id),
        "down": crate::mqtt::down(&dev.device_id),
        "days": crate::mqtt::CERT_DAYS,
    })))
}
