//! Alert settings per org and the delivery log.

use crate::*;
use anyhow::Result;
use chrono::{DateTime, Utc};
use serde::Serialize;
use sqlx::FromRow;

#[derive(Debug, Clone, Serialize, FromRow)]
pub struct AlertSettingsRow {
    pub org_id: String,
    pub email_on: bool,
    pub email_members: bool,
    pub emails: String,
    pub sms_on: bool,
    pub whatsapp_on: bool,
    pub phones: String,
    pub include_simulated: bool,
    pub updated_by: Option<String>,
    pub updated_at: Option<DateTime<Utc>>,
}

impl AlertSettingsRow {
    /// What applies when an org never saved its own: email its owners and admins.
    pub fn defaults(org_id: &str) -> Self {
        Self {
            org_id: org_id.to_owned(),
            email_on: true,
            email_members: true,
            emails: String::new(),
            sms_on: false,
            whatsapp_on: false,
            phones: String::new(),
            include_simulated: false,
            updated_by: None,
            updated_at: None,
        }
    }
}

#[derive(Debug, Clone, Serialize, FromRow)]
pub struct AlertLogRow {
    pub alert_id: String,
    pub channel: String,
    pub recipient: String,
    pub org_id: String,
    pub site_id: Option<String>,
    pub title: String,
    pub status: String,
    pub detail: Option<String>,
    pub created_at: DateTime<Utc>,
}

const SET: &str = "org_id, email_on, email_members, emails, sms_on, whatsapp_on, phones, include_simulated, updated_by, updated_at";
const LOG: &str =
    "alert_id, channel, recipient, org_id, site_id, title, status, detail, created_at";

impl Store {
    pub async fn alert_settings(&self, org_id: &str) -> Result<AlertSettingsRow> {
        let row: Option<AlertSettingsRow> = sqlx::query_as(&format!(
            "SELECT {SET} FROM alert_settings WHERE org_id = $1"
        ))
        .bind(org_id)
        .fetch_optional(&self.db)
        .await?;
        Ok(row.unwrap_or_else(|| AlertSettingsRow::defaults(org_id)))
    }

    pub async fn put_alert_settings(&self, s: &AlertSettingsRow) -> Result<()> {
        sqlx::query(
            "INSERT INTO alert_settings (org_id, email_on, email_members, emails, sms_on, whatsapp_on, phones, include_simulated, updated_by, updated_at) \
             VALUES ($1, $2, $3, $4, $5, $6, $7, $8, $9, now()) \
             ON CONFLICT (org_id) DO UPDATE SET email_on = excluded.email_on, email_members = excluded.email_members, \
             emails = excluded.emails, sms_on = excluded.sms_on, whatsapp_on = excluded.whatsapp_on, phones = excluded.phones, \
             include_simulated = excluded.include_simulated, updated_by = excluded.updated_by, updated_at = now()",
        )
        .bind(&s.org_id)
        .bind(s.email_on)
        .bind(s.email_members)
        .bind(&s.emails)
        .bind(s.sms_on)
        .bind(s.whatsapp_on)
        .bind(&s.phones)
        .bind(s.include_simulated)
        .bind(&s.updated_by)
        .execute(&self.db)
        .await?;
        Ok(())
    }

    /// Has this alert already gone to this recipient on this channel?
    pub async fn alert_sent(&self, alert_id: &str, channel: &str, recipient: &str) -> Result<bool> {
        let r: Option<(String,)> = sqlx::query_as(
            "SELECT status FROM alert_log WHERE alert_id = $1 AND channel = $2 AND recipient = $3",
        )
        .bind(alert_id)
        .bind(channel)
        .bind(recipient)
        .fetch_optional(&self.db)
        .await?;
        Ok(r.is_some_and(|(s,)| s == "sent"))
    }

    pub async fn log_alert(&self, r: &AlertLogRow) -> Result<()> {
        sqlx::query(&format!(
            "INSERT INTO alert_log ({LOG}) VALUES ($1, $2, $3, $4, $5, $6, $7, $8, now()) \
             ON CONFLICT (alert_id, channel, recipient) DO UPDATE SET status = excluded.status, \
             detail = excluded.detail, created_at = now()"
        ))
        .bind(&r.alert_id)
        .bind(&r.channel)
        .bind(&r.recipient)
        .bind(&r.org_id)
        .bind(&r.site_id)
        .bind(&r.title)
        .bind(&r.status)
        .bind(&r.detail)
        .execute(&self.db)
        .await?;
        Ok(())
    }

    pub async fn alert_log(&self, org_id: &str, limit: i64) -> Result<Vec<AlertLogRow>> {
        Ok(sqlx::query_as(&format!(
            "SELECT {LOG} FROM alert_log WHERE org_id = $1 ORDER BY created_at DESC LIMIT $2"
        ))
        .bind(org_id)
        .bind(limit)
        .fetch_all(&self.db)
        .await?)
    }
}
