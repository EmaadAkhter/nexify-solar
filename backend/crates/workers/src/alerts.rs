//! Alerts worker: sends `nexify.alert.*` to the people an org chose.
//!
//! * Email through Resend (RESEND_API_KEY, ALERT_EMAIL_FROM).
//! * SMS and WhatsApp through Twilio (TWILIO_ACCOUNT_SID, TWILIO_AUTH_TOKEN,
//!   TWILIO_SMS_FROM, TWILIO_WHATSAPP_FROM).
//!
//! A channel without its settings is skipped and logged as such. Every
//! attempt goes to `alert_log`, keyed by alert, channel and recipient, so a
//! redelivered message never sends twice.

use crate::Ctx;
use anyhow::{Context, Result};
use domain::alert::{self, Alert};
use futures::StreamExt;
use std::time::Duration;

#[derive(Clone, Debug, Default)]
pub struct Providers {
    pub resend_key: Option<String>,
    pub email_from: String,
    pub resend_url: String,
    pub twilio_sid: Option<String>,
    pub twilio_token: Option<String>,
    pub sms_from: Option<String>,
    pub whatsapp_from: Option<String>,
    pub twilio_url: String,
    pub console_url: String,
}

fn env_opt(k: &str) -> Option<String> {
    std::env::var(k)
        .ok()
        .map(|v| v.trim().to_owned())
        .filter(|v| !v.is_empty())
}

impl Providers {
    pub fn from_env() -> Self {
        Self {
            resend_key: env_opt("RESEND_API_KEY"),
            email_from: env_opt("ALERT_EMAIL_FROM")
                .unwrap_or_else(|| "Nexify alerts <onboarding@resend.dev>".into()),
            resend_url: env_opt("RESEND_API_URL")
                .unwrap_or_else(|| "https://api.resend.com".into()),
            twilio_sid: env_opt("TWILIO_ACCOUNT_SID"),
            twilio_token: env_opt("TWILIO_AUTH_TOKEN"),
            sms_from: env_opt("TWILIO_SMS_FROM"),
            whatsapp_from: env_opt("TWILIO_WHATSAPP_FROM"),
            twilio_url: env_opt("TWILIO_API_URL")
                .unwrap_or_else(|| "https://api.twilio.com".into()),
            console_url: env_opt("CONSOLE_URL").unwrap_or_default(),
        }
    }
    pub fn email_ready(&self) -> bool {
        self.resend_key.is_some()
    }
    fn twilio_ready(&self) -> bool {
        self.twilio_sid.is_some() && self.twilio_token.is_some()
    }
    pub fn sms_ready(&self) -> bool {
        self.twilio_ready() && self.sms_from.is_some()
    }
    pub fn whatsapp_ready(&self) -> bool {
        self.twilio_ready() && self.whatsapp_from.is_some()
    }
}

fn client() -> reqwest::Client {
    reqwest::Client::builder()
        .timeout(Duration::from_secs(15))
        .build()
        .expect("http client")
}

async fn check(r: reqwest::Response) -> Result<()> {
    let st = r.status();
    if st.is_success() {
        return Ok(());
    }
    let body: String = r
        .text()
        .await
        .unwrap_or_default()
        .chars()
        .take(200)
        .collect();
    anyhow::bail!("HTTP {}: {}", st.as_u16(), body)
}

async fn send_email(p: &Providers, to: &str, subject: &str, text: &str) -> Result<()> {
    let key = p.resend_key.as_deref().context("email is not set up")?;
    let r = client()
        .post(format!("{}/emails", p.resend_url.trim_end_matches('/')))
        .bearer_auth(key)
        .json(&serde_json::json!({ "from": p.email_from, "to": [to], "subject": subject, "text": text }))
        .send()
        .await?;
    check(r).await
}

async fn send_twilio(p: &Providers, from: &str, to: &str, body: &str) -> Result<()> {
    let sid = p.twilio_sid.as_deref().context("Twilio is not set up")?;
    let tok = p.twilio_token.as_deref().context("Twilio is not set up")?;
    let r = client()
        .post(format!(
            "{}/2010-04-01/Accounts/{sid}/Messages.json",
            p.twilio_url.trim_end_matches('/')
        ))
        .basic_auth(sid, Some(tok))
        .form(&[("From", from), ("To", to), ("Body", body)])
        .send()
        .await?;
    check(r).await
}

/// One delivery's outcome, for the log and the console's Test button.
#[derive(Debug, Clone, serde::Serialize)]
pub struct Delivery {
    pub channel: String,
    pub recipient: String,
    pub status: String,
    pub detail: Option<String>,
}

/// Send an alert to everyone the org chose. Returns what happened per recipient.
pub async fn deliver(
    ctx: &Ctx,
    p: &Providers,
    org_id: &str,
    site_name: &str,
    a: &Alert,
) -> Result<Vec<Delivery>> {
    let st = ctx.store.alert_settings(org_id).await?;
    let link = if p.console_url.is_empty() || a.site_id.is_empty() {
        String::new()
    } else {
        format!(
            "{}/console/{}",
            p.console_url.trim_end_matches('/'),
            a.site_id
        )
    };
    let mut targets: Vec<(&str, String)> = Vec::new();
    if st.email_on {
        let mut emails = alert::split_list(&st.emails);
        if st.email_members {
            for m in ctx.store.members(org_id).await? {
                if matches!(m.role.as_str(), "owner" | "admin")
                    && !emails.iter().any(|e| e.eq_ignore_ascii_case(&m.email))
                {
                    emails.push(m.email);
                }
            }
        }
        targets.extend(
            emails
                .into_iter()
                .filter(|e| alert::valid_email(e))
                .map(|e| ("email", e)),
        );
    }
    let phones: Vec<String> = alert::split_list(&st.phones)
        .into_iter()
        .filter(|x| alert::valid_phone(x))
        .collect();
    if st.sms_on {
        targets.extend(phones.iter().map(|x| ("sms", x.clone())));
    }
    if st.whatsapp_on {
        targets.extend(phones.iter().map(|x| ("whatsapp", x.clone())));
    }

    let (subject, text) = alert::email(site_name, a, &link);
    let short = alert::short_text(site_name, a, &link);
    let mut out = Vec::new();
    for (channel, to) in targets {
        if a.reason != "test" && ctx.store.alert_sent(&a.id, channel, &to).await? {
            continue;
        }
        let res: Result<()> = match channel {
            "email" if p.email_ready() => send_email(p, &to, &subject, &text).await,
            "sms" if p.sms_ready() => {
                send_twilio(p, p.sms_from.as_deref().unwrap_or(""), &to, &short).await
            }
            "whatsapp" if p.whatsapp_ready() => {
                let from = p.whatsapp_from.as_deref().unwrap_or("");
                let from = if from.starts_with("whatsapp:") {
                    from.to_owned()
                } else {
                    format!("whatsapp:{from}")
                };
                send_twilio(p, &from, &format!("whatsapp:{to}"), &short).await
            }
            _ => Err(anyhow::anyhow!(
                "skipped: {channel} is not set up on the server"
            )),
        };
        let (status, detail) = match res {
            Ok(()) => ("sent", None),
            Err(e) => {
                let msg = format!("{e:#}");
                (
                    if msg.starts_with("skipped") {
                        "skipped"
                    } else {
                        "failed"
                    },
                    Some(msg),
                )
            }
        };
        if status == "failed" {
            tracing::warn!(%channel, alert = %a.id, "alert not delivered: {}", detail.as_deref().unwrap_or(""));
        }
        ctx.store
            .log_alert(&store::AlertLogRow {
                alert_id: a.id.clone(),
                channel: channel.into(),
                recipient: to.clone(),
                org_id: org_id.into(),
                site_id: (!a.site_id.is_empty()).then(|| a.site_id.clone()),
                title: a.title.clone(),
                status: status.into(),
                detail: detail.clone(),
                created_at: chrono::Utc::now(),
            })
            .await?;
        out.push(Delivery {
            channel: channel.into(),
            recipient: to,
            status: status.into(),
            detail,
        });
    }
    Ok(out)
}

pub async fn run(ctx: Ctx) -> Result<()> {
    let p = Providers::from_env();
    tracing::info!(
        email = p.email_ready(),
        sms = p.sms_ready(),
        whatsapp = p.whatsapp_ready(),
        "alerts listening"
    );
    let mut msgs = ctx
        .bus
        .consumer(
            domain::subjects::STREAM_SERVER,
            "alerts",
            &domain::subjects::server_event("alert", "*"),
        )
        .await?;
    while let Some(msg) = msgs.next().await {
        let msg = msg.map_err(|e| anyhow::anyhow!(e))?;
        if let Ok(a) = serde_json::from_slice::<Alert>(&msg.payload)
            && let Err(e) = handle(&ctx, &p, &a).await
        {
            tracing::error!(alert = %a.id, "alert failed: {e:#}");
            continue; // redelivered later
        }
        msg.ack().await.map_err(|e| anyhow::anyhow!(e))?;
    }
    Ok(())
}

async fn handle(ctx: &Ctx, p: &Providers, a: &Alert) -> Result<()> {
    let Some(site) = ctx.store.site(&a.site_id).await? else {
        return Ok(());
    };
    let Some(org) = site.org_id.clone() else {
        return Ok(());
    };
    if a.device_id.starts_with("sim-") && !ctx.store.alert_settings(&org).await?.include_simulated {
        return Ok(());
    }
    let name = site.name.clone().unwrap_or_else(|| a.site_id.clone());
    deliver(ctx, p, &org, &name, a).await?;
    Ok(())
}
