//! Orgs, sites, devices, claim codes, API tokens and cases.

use crate::*;
use anyhow::Result;
use chrono::Utc;
use futures::TryStreamExt;

/// Outcome of trying to claim a device for a site.
#[derive(Debug, PartialEq, Eq)]
pub enum ClaimResult {
    Claimed,
    /// Already belongs to an org (maybe this one).
    AlreadyClaimed(Option<String>),
    UnknownDevice,
}

impl Store {
    /// Register a device at flashing time. Returns false if it already exists.
    pub async fn register_device(&self, device_id: &str, kind: &str, key_ver: i32) -> Result<bool> {
        let row = DeviceRow {
            device_id: device_id.to_owned(),
            kind: Some(kind.to_owned()),
            key_ver: Some(key_ver),
            org_id: None,
            site_id: None,
            name: None,
            fw: None,
            registered_at: Some(Utc::now()),
            claimed_at: None,
            revoked: Some(false),
        };
        let res = self.s.execute_unpaged(&self.q.insert_device, row).await?;
        applied(res)
    }

    pub async fn device(&self, device_id: &str) -> Result<Option<DeviceRow>> {
        let res = self
            .s
            .execute_unpaged(&self.q.get_device, (device_id,))
            .await?
            .into_rows_result()?;
        Ok(res.maybe_first_row::<DeviceRow>()?)
    }

    pub async fn set_fw(&self, device_id: &str, fw: &str) -> Result<()> {
        self.s
            .execute_unpaged(&self.q.touch_device, (fw, device_id))
            .await?;
        Ok(())
    }

    /// Bind a device to an org and site. Lightweight transaction, so two
    /// people typing the same code cannot both win.
    pub async fn claim_device(
        &self,
        device_id: &str,
        org_id: &str,
        site_id: &str,
        name: &str,
    ) -> Result<ClaimResult> {
        let Some(dev) = self.device(device_id).await? else {
            return Ok(ClaimResult::UnknownDevice);
        };
        if dev.org_id.is_some() {
            return Ok(ClaimResult::AlreadyClaimed(dev.org_id));
        }
        let res = self
            .s
            .execute_unpaged(
                &self.q.claim_device,
                (org_id, site_id, name, Utc::now(), device_id),
            )
            .await?;
        if !applied(res)? {
            let now = self.device(device_id).await?.and_then(|d| d.org_id);
            return Ok(ClaimResult::AlreadyClaimed(now));
        }
        self.s
            .execute_unpaged(
                &self.q.insert_device_by_site,
                (site_id, device_id, dev.kind.as_deref(), name),
            )
            .await?;
        Ok(ClaimResult::Claimed)
    }

    pub async fn site_devices(&self, site_id: &str) -> Result<Vec<SiteDeviceRow>> {
        let res = self
            .s
            .execute_unpaged(&self.q.devices_by_site, (site_id,))
            .await?
            .into_rows_result()?;
        Ok(res.rows::<SiteDeviceRow>()?.collect::<Result<_, _>>()?)
    }

    pub async fn unlink_site_device(&self, site_id: &str, device_id: &str) -> Result<()> {
        self.s
            .execute_unpaged(&self.q.delete_device_by_site, (site_id, device_id))
            .await?;
        Ok(())
    }

    /// Store a fresh claim code. Returns false on the (rare) collision.
    pub async fn put_claim_code(&self, code: &str, device_id: &str) -> Result<bool> {
        let res = self
            .s
            .execute_unpaged(&self.q.put_code, (code, device_id, Utc::now()))
            .await?;
        applied(res)
    }

    pub async fn claim_code_device(&self, code: &str) -> Result<Option<String>> {
        let res = self
            .s
            .execute_unpaged(&self.q.get_code, (code,))
            .await?
            .into_rows_result()?;
        Ok(res.maybe_first_row::<(String,)>()?.map(|r| r.0))
    }

    pub async fn delete_claim_code(&self, code: &str) -> Result<()> {
        self.s.execute_unpaged(&self.q.delete_code, (code,)).await?;
        Ok(())
    }

    pub async fn put_token(&self, token: &str, org_id: &str, label: &str) -> Result<()> {
        let h = domain::auth::sha256_hex(token);
        self.s
            .execute_unpaged(&self.q.put_token, (h, org_id, label, Utc::now()))
            .await?;
        Ok(())
    }

    pub async fn token_org(&self, token: &str) -> Result<Option<String>> {
        let h = domain::auth::sha256_hex(token);
        let res = self
            .s
            .execute_unpaged(&self.q.get_token, (h,))
            .await?
            .into_rows_result()?;
        Ok(res
            .maybe_first_row::<(Option<String>,)>()?
            .and_then(|r| r.0))
    }

    pub async fn ensure_org(&self, org_id: &str, name: &str) -> Result<()> {
        self.s
            .execute_unpaged(&self.q.put_org, (org_id, name, Utc::now()))
            .await?;
        Ok(())
    }

    pub async fn put_site(&self, site: &SiteRow) -> Result<()> {
        let org = site.org_id.clone().unwrap_or_default();
        self.s.execute_unpaged(&self.q.put_site, site).await?;
        self.s
            .execute_unpaged(
                &self.q.put_site_by_org,
                (
                    org,
                    &site.site_id,
                    &site.name,
                    &site.city,
                    site.lat,
                    site.lon,
                    site.system_kw,
                    site.tariff_inr,
                    site.demo,
                    Utc::now(),
                ),
            )
            .await?;
        Ok(())
    }

    pub async fn site(&self, site_id: &str) -> Result<Option<SiteRow>> {
        let res = self
            .s
            .execute_unpaged(&self.q.get_site, (site_id,))
            .await?
            .into_rows_result()?;
        Ok(res.maybe_first_row::<SiteRow>()?)
    }

    pub async fn sites(&self, org_id: &str) -> Result<Vec<SiteRow>> {
        let mut rows = self
            .s
            .execute_iter(self.q.sites_by_org.clone(), (org_id,))
            .await?
            .rows_stream::<SiteRow>()?;
        let mut out = vec![];
        while let Some(r) = rows.try_next().await? {
            out.push(r);
        }
        Ok(out)
    }

    /// Write a case's machine-made columns. Acknowledgement and notes are
    /// left alone, so the cases worker never overwrites what a person wrote.
    pub async fn put_case(&self, row: &CaseRow) -> Result<()> {
        self.s
            .execute_unpaged(
                &self.q.put_case,
                (
                    &row.site_id,
                    row.case_id,
                    &row.device_id,
                    row.opened,
                    &row.cause,
                    &row.title,
                    &row.outcome,
                    &row.steps,
                ),
            )
            .await?;
        Ok(())
    }

    pub async fn case(
        &self,
        site_id: &str,
        case_id: scylla::value::CqlTimeuuid,
    ) -> Result<Option<CaseRow>> {
        let res = self
            .s
            .execute_unpaged(&self.q.get_case, (site_id, case_id))
            .await?
            .into_rows_result()?;
        Ok(res.maybe_first_row::<CaseRow>()?)
    }

    pub async fn ack_case(
        &self,
        site_id: &str,
        case_id: scylla::value::CqlTimeuuid,
        by: &str,
    ) -> Result<()> {
        self.s
            .execute_unpaged(&self.q.ack_case, (Utc::now(), by, site_id, case_id))
            .await?;
        Ok(())
    }

    /// Append a note (a JSON string) to a case; atomic, so two people can write at once.
    pub async fn add_case_note(
        &self,
        site_id: &str,
        case_id: scylla::value::CqlTimeuuid,
        note: &str,
    ) -> Result<()> {
        self.s
            .execute_unpaged(&self.q.note_case, (vec![note], site_id, case_id))
            .await?;
        Ok(())
    }

    /// Rename a device everywhere the console shows it.
    pub async fn rename_device(
        &self,
        device_id: &str,
        site_id: &str,
        kind: Option<&str>,
        name: &str,
    ) -> Result<()> {
        self.s
            .execute_unpaged(&self.q.rename_device, (name, device_id))
            .await?;
        self.s
            .execute_unpaged(
                &self.q.insert_device_by_site,
                (site_id, device_id, kind, name),
            )
            .await?;
        Ok(())
    }

    /// Take a device off its site and org, so it can be claimed again.
    /// Lightweight transaction against the claim. Returns false if the
    /// device no longer belonged to `org_id`.
    pub async fn unclaim_device(&self, device_id: &str, org_id: &str) -> Result<bool> {
        let dev = self.device(device_id).await?;
        let res = self
            .s
            .execute_unpaged(&self.q.unclaim_device, (device_id, org_id))
            .await?;
        if !applied(res)? {
            return Ok(false);
        }
        if let Some(site) = dev.and_then(|d| d.site_id) {
            self.unlink_site_device(&site, device_id).await?;
        }
        Ok(true)
    }

    pub async fn cases(&self, site_id: &str, limit: i32) -> Result<Vec<CaseRow>> {
        let res = self
            .s
            .execute_unpaged(&self.q.cases_by_site, (site_id, limit))
            .await?
            .into_rows_result()?;
        Ok(res.rows::<CaseRow>()?.collect::<Result<_, _>>()?)
    }
}

/// Read the `[applied]` column of a lightweight-transaction result. It is
/// always column 0; on failure the current row's columns follow it.
fn applied(res: scylla::response::query_result::QueryResult) -> Result<bool> {
    let rows = res.into_rows_result()?;
    let mut it = rows.rows::<scylla::value::Row>()?;
    let row = it
        .next()
        .transpose()?
        .ok_or_else(|| anyhow::anyhow!("empty LWT result"))?;
    Ok(matches!(
        row.columns.first(),
        Some(Some(scylla::value::CqlValue::Boolean(true)))
    ))
}
