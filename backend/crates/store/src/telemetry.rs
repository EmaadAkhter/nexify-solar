use crate::*;
use anyhow::Result;
use chrono::NaiveDate;
use futures::TryStreamExt;

const READING_COLS: &str = "device_id, day, ts, v, i, p, pe, pr, lo, gc, gt, gs, gcs, el, sr, di, tp, ta, vd, cf, ac, rb, ly";
const SWEEP_COLS: &str =
    "device_id, month, ts, g, tc, voc, isc, pmax, vmp, imp, ff, rs, humps, pexp, ms, v, i";
const ROLLUP_COLS: &str =
    "device_id, day, bucket, n, p, pe, p_clear, dust, shade, wiring, unexplained";
const STATE_COLS: &str = "device_id, last_seen, verdict, confidence, action, robot, pr, loss_pct, p, pe, kwh_today, kwh_lost_today, day, sensors";
const DEVICE_COLS: &str =
    "device_id, kind, key_ver, org_id, site_id, name, fw, registered_at, claimed_at, revoked";
const SITE_COLS: &str = "site_id, org_id, name, city, lat, lon, system_kw, tariff_inr, demo";
const CASE_COLS: &str = "site_id, case_id, device_id, opened, cause, title, outcome, steps";
const CASE_READ_COLS: &str =
    "site_id, case_id, device_id, opened, cause, title, outcome, steps, acked_at, acked_by, notes";

fn insert(table: &str, cols: &str) -> String {
    let marks = vec!["?"; cols.split(',').count()].join(", ");
    format!("INSERT INTO nexify.{table} ({cols}) VALUES ({marks})")
}

impl Prepared {
    pub(crate) async fn new(s: &Session) -> Result<Self> {
        let p = |q: String| async move { s.prepare(q).await };
        Ok(Self {
            insert_reading: p(insert("readings_by_device_day", READING_COLS)).await?,
            readings_day: p(format!(
                "SELECT {READING_COLS} FROM nexify.readings_by_device_day WHERE device_id = ? AND day = ? AND ts >= ? AND ts < ?"
            ))
            .await?,
            insert_sweep: p(insert("sweeps_by_device_month", SWEEP_COLS)).await?,
            sweeps_month: p(format!(
                "SELECT {SWEEP_COLS} FROM nexify.sweeps_by_device_month WHERE device_id = ? AND month = ? LIMIT ?"
            ))
            .await?,
            sweeps_range: p(format!(
                "SELECT {SWEEP_COLS} FROM nexify.sweeps_by_device_month WHERE device_id = ? AND month = ? AND ts >= ? AND ts < ? LIMIT ?"
            ))
            .await?,
            insert_event: p("INSERT INTO nexify.events_by_device_month (device_id, month, ts, event_id, type, data) \
                             VALUES (?, ?, ?, ?, ?, ?)"
                .into())
            .await?,
            events_month: p("SELECT ts, type, data FROM nexify.events_by_device_month WHERE device_id = ? AND month = ? LIMIT ?"
                .into())
            .await?,
            upsert_rollup: p(insert("rollup_15m_by_device_day", ROLLUP_COLS)).await?,
            rollups_day: p(format!(
                "SELECT {ROLLUP_COLS} FROM nexify.rollup_15m_by_device_day WHERE device_id = ? AND day = ?"
            ))
            .await?,
            upsert_loss_hour: p(insert("loss_hourly_by_device_month", "device_id, month, hour, n, loss_sum")).await?,
            loss_hours_month: p("SELECT device_id, month, hour, n, loss_sum FROM nexify.loss_hourly_by_device_month \
                                 WHERE device_id = ? AND month = ? AND hour >= ?"
                .into())
            .await?,
            upsert_state: p(insert("device_state", STATE_COLS)).await?,
            get_state: p(format!("SELECT {STATE_COLS} FROM nexify.device_state WHERE device_id = ?")).await?,
            upsert_attachment: p(insert(
                "attachments_by_dock",
                "dock_id, slot, kind, serial, status, first_seen, last_seen",
            ))
            .await?,
            attachments: p("SELECT dock_id, slot, kind, serial, status, first_seen, last_seen \
                            FROM nexify.attachments_by_dock WHERE dock_id = ?"
                .into())
            .await?,
            insert_device: p(format!("{} IF NOT EXISTS", insert("devices", DEVICE_COLS))).await?,
            get_device: p(format!("SELECT {DEVICE_COLS} FROM nexify.devices WHERE device_id = ?")).await?,
            touch_device: p("UPDATE nexify.devices SET fw = ? WHERE device_id = ?".into()).await?,
            claim_device: p("UPDATE nexify.devices SET org_id = ?, site_id = ?, name = ?, claimed_at = ? \
                             WHERE device_id = ? IF org_id = null"
                .into())
            .await?,
            insert_device_by_site: p(insert("devices_by_site", "site_id, device_id, kind, name")).await?,
            delete_device_by_site: p("DELETE FROM nexify.devices_by_site WHERE site_id = ? AND device_id = ?".into()).await?,
            devices_by_site: p("SELECT device_id, kind, name FROM nexify.devices_by_site WHERE site_id = ?".into()).await?,
            put_code: p("INSERT INTO nexify.pairing_codes (code, device_id, created_at) VALUES (?, ?, ?) IF NOT EXISTS".into())
                .await?,
            get_code: p("SELECT device_id FROM nexify.pairing_codes WHERE code = ?".into()).await?,
            delete_code: p("DELETE FROM nexify.pairing_codes WHERE code = ?".into()).await?,
            put_token: p(insert("api_tokens", "token_hash, org_id, label, created_at")).await?,
            get_token: p("SELECT org_id FROM nexify.api_tokens WHERE token_hash = ?".into()).await?,
            put_org: p(format!("{} IF NOT EXISTS", insert("orgs", "org_id, name, created_at"))).await?,
            put_site: p(insert("sites", SITE_COLS)).await?,
            put_site_by_org: p(insert(
                "sites_by_org",
                "org_id, site_id, name, city, lat, lon, system_kw, tariff_inr, demo, created_at",
            ))
            .await?,
            get_site: p(format!("SELECT {SITE_COLS} FROM nexify.sites WHERE site_id = ?")).await?,
            sites_by_org: p("SELECT site_id, org_id, name, city, lat, lon, system_kw, tariff_inr, demo \
                             FROM nexify.sites_by_org WHERE org_id = ?"
                .into())
            .await?,
            put_case: p(insert("cases_by_site", CASE_COLS)).await?,
            cases_by_site: p(format!("SELECT {CASE_READ_COLS} FROM nexify.cases_by_site WHERE site_id = ? LIMIT ?")).await?,
            get_case: p(format!("SELECT {CASE_READ_COLS} FROM nexify.cases_by_site WHERE site_id = ? AND case_id = ?")).await?,
            ack_case: p("UPDATE nexify.cases_by_site SET acked_at = ?, acked_by = ? WHERE site_id = ? AND case_id = ?".into()).await?,
            note_case: p("UPDATE nexify.cases_by_site SET notes = notes + ? WHERE site_id = ? AND case_id = ?".into()).await?,
            put_command: p(insert("commands_by_device", "device_id, cmd_id, kind, status, created_at, created_by")).await?,
            commands: p("SELECT device_id, cmd_id, kind, status, created_at, created_by, sent_at, done_at, result \
                         FROM nexify.commands_by_device WHERE device_id = ? LIMIT ?".into()).await?,
            command_sent: p("UPDATE nexify.commands_by_device SET status = 'sent', sent_at = ? WHERE device_id = ? AND cmd_id = ?".into()).await?,
            command_done: p("UPDATE nexify.commands_by_device SET status = ?, done_at = ?, result = ? WHERE device_id = ? AND cmd_id = ?".into()).await?,
            rename_device: p("UPDATE nexify.devices SET name = ? WHERE device_id = ?".into()).await?,
            unclaim_device: p("UPDATE nexify.devices SET org_id = null, site_id = null, name = null, claimed_at = null \
                               WHERE device_id = ? IF org_id = ?".into()).await?,
        })
    }
}

/// UTC days touched by [t0, t1).
pub fn days_between(t0: i64, t1: i64) -> Vec<NaiveDate> {
    let mut out = vec![];
    let mut d = domain::time::day(t0);
    let last = domain::time::day((t1 - 1).max(t0));
    while d <= last {
        out.push(d);
        d = d.succ_opt().expect("date in range");
    }
    out
}

/// Months touched by [t0, t1), newest first.
pub fn months_between(t0: i64, t1: i64) -> Vec<String> {
    let mut out: Vec<String> = days_between(t0, t1)
        .into_iter()
        .map(|d| d.format("%Y-%m").to_string())
        .collect();
    out.dedup();
    out.reverse();
    out
}

impl Store {
    pub async fn insert_reading(&self, device_id: &str, r: &domain::Reading) -> Result<()> {
        self.s
            .execute_unpaged(
                &self.q.insert_reading,
                ReadingWrite::from(ReadingRow::from_domain(device_id, r)),
            )
            .await?;
        Ok(())
    }

    /// Readings in [t0, t1), oldest first.
    pub async fn readings(
        &self,
        device_id: &str,
        t0: i64,
        t1: i64,
    ) -> Result<Vec<domain::Reading>> {
        let mut out = vec![];
        for day in days_between(t0, t1) {
            let mut rows = self
                .s
                .execute_iter(
                    self.q.readings_day.clone(),
                    (device_id, day, ts(t0), ts(t1)),
                )
                .await?
                .rows_stream::<ReadingRow>()?;
            let mut part = vec![];
            while let Some(r) = rows.try_next().await? {
                part.push(r.into_domain());
            }
            part.reverse(); // stored newest first
            out.extend(part);
        }
        Ok(out)
    }

    pub async fn insert_sweep(&self, device_id: &str, sw: &domain::Sweep) -> Result<()> {
        self.s
            .execute_unpaged(&self.q.insert_sweep, SweepRow::from_domain(device_id, sw))
            .await?;
        Ok(())
    }

    /// Newest sweeps first, searching back up to `months` months.
    pub async fn recent_sweeps(
        &self,
        device_id: &str,
        limit: i32,
        months: i64,
    ) -> Result<Vec<domain::Sweep>> {
        let now = domain::time::now();
        let mut out = vec![];
        for m in months_between(now - months * 31 * 86400, now + 1) {
            let res = self
                .s
                .execute_unpaged(
                    &self.q.sweeps_month,
                    (device_id, m, limit - out.len() as i32),
                )
                .await?
                .into_rows_result()?;
            for r in res.rows::<SweepRow>()? {
                out.push(r?.into_domain());
            }
            if out.len() as i32 >= limit {
                break;
            }
        }
        Ok(out)
    }

    /// Sweeps in [t0, t1), newest first, at most `limit`.
    pub async fn sweeps_between(
        &self,
        device_id: &str,
        t0: i64,
        t1: i64,
        limit: i32,
    ) -> Result<Vec<domain::Sweep>> {
        let mut out = vec![];
        for m in months_between(t0, t1) {
            let res = self
                .s
                .execute_unpaged(
                    &self.q.sweeps_range,
                    (device_id, m, ts(t0), ts(t1), limit - out.len() as i32),
                )
                .await?
                .into_rows_result()?;
            for r in res.rows::<SweepRow>()? {
                out.push(r?.into_domain());
            }
            if out.len() as i32 >= limit {
                break;
            }
        }
        Ok(out)
    }

    pub async fn insert_event(&self, device_id: &str, e: &domain::DeviceEvent) -> Result<()> {
        // A v1 uuid built from the event time keeps re-delivery idempotent.
        let id = event_uuid(device_id, e);
        self.s
            .execute_unpaged(
                &self.q.insert_event,
                (
                    device_id,
                    domain::time::month(e.t),
                    ts(e.t),
                    id,
                    &e.kind,
                    e.data.to_string(),
                ),
            )
            .await?;
        Ok(())
    }

    pub async fn recent_events(&self, device_id: &str, limit: i32) -> Result<Vec<EventRow>> {
        let now = domain::time::now();
        let mut out = vec![];
        for m in months_between(now - 62 * 86400, now + 1) {
            let res = self
                .s
                .execute_unpaged(
                    &self.q.events_month,
                    (device_id, m, limit - out.len() as i32),
                )
                .await?
                .into_rows_result()?;
            for r in res.rows::<EventRow>()? {
                out.push(r?);
            }
            if out.len() as i32 >= limit {
                break;
            }
        }
        Ok(out)
    }

    pub async fn upsert_rollup(&self, row: &RollupRow) -> Result<()> {
        self.s.execute_unpaged(&self.q.upsert_rollup, row).await?;
        Ok(())
    }

    pub async fn rollups(&self, device_id: &str, t0: i64, t1: i64) -> Result<Vec<RollupRow>> {
        let mut out = vec![];
        for day in days_between(t0, t1) {
            let res = self
                .s
                .execute_unpaged(&self.q.rollups_day, (device_id, day))
                .await?
                .into_rows_result()?;
            for r in res.rows::<RollupRow>()? {
                let r = r?;
                let b = r.bucket.timestamp();
                if b >= t0 && b < t1 {
                    out.push(r);
                }
            }
        }
        Ok(out)
    }

    pub async fn upsert_loss_hour(&self, row: &LossHourRow) -> Result<()> {
        self.s
            .execute_unpaged(&self.q.upsert_loss_hour, row)
            .await?;
        Ok(())
    }

    pub async fn loss_hours(&self, device_id: &str, t0: i64) -> Result<Vec<LossHourRow>> {
        let mut out = vec![];
        for m in months_between(t0, domain::time::now() + 1) {
            let res = self
                .s
                .execute_unpaged(&self.q.loss_hours_month, (device_id, m, ts(t0)))
                .await?
                .into_rows_result()?;
            for r in res.rows::<LossHourRow>()? {
                out.push(r?);
            }
        }
        out.sort_by_key(|r| r.hour);
        Ok(out)
    }

    pub async fn upsert_state(&self, row: &DeviceStateRow) -> Result<()> {
        self.s.execute_unpaged(&self.q.upsert_state, row).await?;
        Ok(())
    }

    pub async fn state(&self, device_id: &str) -> Result<Option<DeviceStateRow>> {
        let res = self
            .s
            .execute_unpaged(&self.q.get_state, (device_id,))
            .await?
            .into_rows_result()?;
        Ok(res.maybe_first_row::<DeviceStateRow>()?)
    }

    pub async fn upsert_attachment(&self, row: &AttachmentRow) -> Result<()> {
        self.s
            .execute_unpaged(&self.q.upsert_attachment, row)
            .await?;
        Ok(())
    }

    pub async fn attachments(&self, dock_id: &str) -> Result<Vec<AttachmentRow>> {
        let res = self
            .s
            .execute_unpaged(&self.q.attachments, (dock_id,))
            .await?
            .into_rows_result()?;
        Ok(res.rows::<AttachmentRow>()?.collect::<Result<_, _>>()?)
    }
}

/// Deterministic time-uuid for an event: same device, time, type and data
/// always give the same id, so a redelivered message overwrites itself.
pub fn event_uuid(device_id: &str, e: &domain::DeviceEvent) -> scylla::value::CqlTimeuuid {
    let digest = domain::auth::sha256_hex(&format!("{device_id}|{}|{}|{}", e.t, e.kind, e.data));
    let x = u64::from_str_radix(&digest[..16], 16)
        .expect("hex")
        .to_be_bytes();
    let node = [x[0], x[1], x[2], x[3], x[4], x[5]];
    let ctx = uuid::Timestamp::from_unix(uuid::NoContext, e.t.max(0) as u64, 0);
    let mut id = uuid::Uuid::new_v1(ctx, &node);
    // Mix two more hash bytes into the clock sequence.
    let mut b = *id.as_bytes();
    b[8] = (b[8] & 0xC0) | (x[6] & 0x3F);
    b[9] = x[7];
    id = uuid::Uuid::from_bytes(b);
    scylla::value::CqlTimeuuid::from(id)
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn ranges() {
        let t0 = 1_765_238_400; // 2025-12-09 00:00 UTC
        assert_eq!(days_between(t0, t0 + 86400).len(), 1);
        assert_eq!(days_between(t0 - 1, t0 + 1).len(), 2);
        assert_eq!(
            months_between(t0 - 10 * 86400, t0),
            vec!["2025-12", "2025-11"]
        );
    }
    #[test]
    fn event_ids_are_stable() {
        let e = domain::DeviceEvent {
            t: 1_765_238_400,
            kind: "boot".into(),
            data: serde_json::json!({}),
        };
        assert_eq!(event_uuid("d", &e), event_uuid("d", &e));
        assert_ne!(event_uuid("d", &e), event_uuid("e", &e));
    }
}
