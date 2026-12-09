//! Who hears about a site that needs a person, and how: email, SMS, WhatsApp.
//!
//!   GET  /v1/org/alerts        settings, which channels the server can send, recent log (viewer)
//!   PATCH /v1/org/alerts       save settings (admin)
//!   POST /v1/org/alerts/test   send a test alert to everyone set up (admin)

use crate::error::{ApiError, ApiResult};
use crate::state::AppState;
use axum::Json;
use axum::extract::State;
use axum::http::HeaderMap;
use domain::account::Role;
use domain::alert::{self, Alert};
use serde::Deserialize;
use serde_json::{Value, json};
use workers::alerts::Providers;

const MAX_EACH: usize = 5;

fn settings_json(s: &store::AlertSettingsRow) -> Value {
    json!({
        "emailOn": s.email_on, "emailMembers": s.email_members,
        "emails": alert::split_list(&s.emails),
        "smsOn": s.sms_on, "whatsappOn": s.whatsapp_on,
        "phones": alert::split_list(&s.phones),
        "includeSimulated": s.include_simulated,
        "updatedBy": s.updated_by, "updatedAt": s.updated_at,
    })
}

fn channels(p: &Providers) -> Value {
    json!({ "email": p.email_ready(), "sms": p.sms_ready(), "whatsapp": p.whatsapp_ready() })
}

pub async fn get(State(app): State<AppState>, h: HeaderMap) -> ApiResult<Json<Value>> {
    let p = app.auth_org(&h, Role::Viewer).await?;
    let s = app.store().alert_settings(&p.org).await?;
    let log = app.store().alert_log(&p.org, 30).await?;
    Ok(Json(json!({
        "settings": settings_json(&s),
        "channels": channels(&Providers::from_env()),
        "log": log.iter().map(|r| json!({
            "alertId": r.alert_id, "channel": r.channel, "recipient": r.recipient,
            "siteId": r.site_id, "title": r.title, "status": r.status,
            "detail": r.detail, "at": r.created_at,
        })).collect::<Vec<_>>(),
        "canEdit": p.role >= Role::Admin,
    })))
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct Edit {
    email_on: bool,
    email_members: bool,
    #[serde(default)]
    emails: Vec<String>,
    sms_on: bool,
    whatsapp_on: bool,
    #[serde(default)]
    phones: Vec<String>,
    #[serde(default)]
    include_simulated: bool,
    by: Option<String>,
}

fn clean_list(v: &[String], ok: fn(&str) -> bool, what: &str) -> ApiResult<String> {
    let list = alert::split_list(&v.join("\n"));
    if list.len() > MAX_EACH {
        return Err(ApiError::bad(format!("Add at most {MAX_EACH} {what}s.")));
    }
    if let Some(bad) = list.iter().find(|x| !ok(x)) {
        return Err(ApiError::bad(match what {
            "phone number" => format!(
                "“{bad}” is not a phone number. Write it with the country code, like +919812345678."
            ),
            _ => format!("“{bad}” is not an email address."),
        }));
    }
    Ok(list.join("\n"))
}

pub async fn save(
    State(app): State<AppState>,
    h: HeaderMap,
    Json(e): Json<Edit>,
) -> ApiResult<Json<Value>> {
    let p = app.auth_org(&h, Role::Admin).await?;
    let emails = clean_list(&e.emails, alert::valid_email, "email address")?;
    let phones = clean_list(&e.phones, alert::valid_phone, "phone number")?;
    if (e.sms_on || e.whatsapp_on) && phones.is_empty() {
        return Err(ApiError::bad("Add a phone number for SMS or WhatsApp."));
    }
    let row = store::AlertSettingsRow {
        org_id: p.org.clone(),
        email_on: e.email_on,
        email_members: e.email_members,
        emails,
        sms_on: e.sms_on,
        whatsapp_on: e.whatsapp_on,
        phones,
        include_simulated: e.include_simulated,
        updated_by: Some(p.who(e.by)),
        updated_at: None,
    };
    app.store().put_alert_settings(&row).await?;
    let saved = app.store().alert_settings(&p.org).await?;
    Ok(Json(
        json!({ "ok": true, "settings": settings_json(&saved) }),
    ))
}

#[derive(Deserialize, Default)]
pub struct TestReq {
    by: Option<String>,
}

pub async fn test(
    State(app): State<AppState>,
    h: HeaderMap,
    body: Option<Json<TestReq>>,
) -> ApiResult<Json<Value>> {
    let p = app.auth_org(&h, Role::Admin).await?;
    let by = p.who(body.and_then(|b| b.0.by));
    let org_name = app
        .store()
        .org_name(&p.org)
        .await?
        .unwrap_or_else(|| p.org.clone());
    let now = chrono::Utc::now();
    let a = Alert {
        id: format!("test:{}", now.timestamp_millis()),
        device_id: String::new(),
        site_id: String::new(),
        case_id: String::new(),
        reason: "test".into(),
        title: "Test alert".into(),
        detail: format!("{by} sent this from the console to check alerts reach you."),
        t: now.timestamp(),
    };
    let out =
        workers::alerts::deliver(&app.ctx, &Providers::from_env(), &p.org, &org_name, &a).await?;
    if out.is_empty() {
        return Err(ApiError::bad(
            "Nobody to send to: turn on a channel and add someone first.",
        ));
    }
    Ok(Json(json!({ "deliveries": out })))
}
