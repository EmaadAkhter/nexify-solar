//! Readings, sweeps, events, rollups, device state and attachments.

use crate::*;
use anyhow::Result;

const READING_COLS: &str =
    "ts, v, i, p, pe, pr, lo, gc, gt, gs, gcs, el, sr, di, tp, ta, vd, cf, ac, rb, ly";
const SWEEP_COLS: &str = "ts, g, tc, voc, isc, pmax, vmp, imp, ff, rs, humps, pexp, ms, v, i";
const ROLLUP_COLS: &str =
    "device_id, bucket, n, p, pe, p_clear, dust, shade, wiring, unexplained, loss_sum, loss_n";
const STATE_COLS: &str = "device_id, last_seen, verdict, confidence, action, robot, pr, loss_pct, p, pe, kwh_today, kwh_lost_today, day, sensors";

impl Store {
    pub async fn insert_reading(&self, device_id: &str, r: &domain::Reading) -> Result<()> {
        sqlx::query(
            "UPSERT INTO readings (device_id, ts, v, i, p, pe, pr, lo, gc, gt, gs, gcs, el, sr, di, tp, ta, vd, cf, ac, rb, ly) \
             VALUES ($1, $2, $3, $4, $5, $6, $7, $8, $9, $10, $11, $12, $13, $14, $15, $16, $17, $18, $19, $20, $21, $22)",
        )
        .bind(device_id)
        .bind(ts(r.t))
        .bind(r.v)
        .bind(r.i)
        .bind(r.p)
        .bind(r.pe)
        .bind(r.pr)
        .bind(r.lo)
        .bind(r.gc)
        .bind(r.gt)
        .bind(r.gs)
        .bind(r.gcs)
        .bind(r.el)
        .bind(r.sr)
        .bind(r.di)
        .bind(r.tp)
        .bind(r.ta)
        .bind(r.vd.as_str())
        .bind(r.cf)
        .bind(&r.ac)
        .bind(&r.rb)
        .bind(r.ly)
        .execute(&self.db)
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
        let rows: Vec<ReadingRow> = sqlx::query_as(&format!(
            "SELECT {READING_COLS} FROM readings WHERE device_id = $1 AND ts >= $2 AND ts < $3 ORDER BY ts"
        ))
        .bind(device_id)
        .bind(ts(t0))
        .bind(ts(t1))
        .fetch_all(&self.db)
        .await?;
        Ok(rows.into_iter().map(ReadingRow::into_domain).collect())
    }

    pub async fn insert_sweep(&self, device_id: &str, s: &domain::Sweep) -> Result<()> {
        sqlx::query(
            "UPSERT INTO sweeps (device_id, ts, g, tc, voc, isc, pmax, vmp, imp, ff, rs, humps, pexp, ms, v, i) \
             VALUES ($1, $2, $3, $4, $5, $6, $7, $8, $9, $10, $11, $12, $13, $14, $15, $16)",
        )
        .bind(device_id)
        .bind(ts(s.t))
        .bind(s.g)
        .bind(s.tc)
        .bind(s.voc)
        .bind(s.isc)
        .bind(s.pmax)
        .bind(s.vmp)
        .bind(s.imp)
        .bind(s.ff)
        .bind(s.rs)
        .bind(s.humps)
        .bind(s.pexp)
        .bind(s.ms)
        .bind(&s.v)
        .bind(&s.i)
        .execute(&self.db)
        .await?;
        Ok(())
    }

    /// Newest sweeps first, from the last `months` × 31 days.
    pub async fn recent_sweeps(
        &self,
        device_id: &str,
        limit: i32,
        months: i64,
    ) -> Result<Vec<domain::Sweep>> {
        let since = domain::time::now() - months * 31 * 86400;
        self.sweeps_between(device_id, since, domain::time::now() + 1, limit)
            .await
    }

    /// Sweeps in [t0, t1), newest first, at most `limit`.
    pub async fn sweeps_between(
        &self,
        device_id: &str,
        t0: i64,
        t1: i64,
        limit: i32,
    ) -> Result<Vec<domain::Sweep>> {
        let rows: Vec<SweepRow> = sqlx::query_as(&format!(
            "SELECT {SWEEP_COLS} FROM sweeps WHERE device_id = $1 AND ts >= $2 AND ts < $3 ORDER BY ts DESC LIMIT $4"
        ))
        .bind(device_id)
        .bind(ts(t0))
        .bind(ts(t1))
        .bind(limit as i64)
        .fetch_all(&self.db)
        .await?;
        Ok(rows.into_iter().map(SweepRow::into_domain).collect())
    }

    pub async fn insert_event(&self, device_id: &str, e: &domain::DeviceEvent) -> Result<()> {
        // A uuid built from the event keeps re-delivery idempotent.
        sqlx::query(
            "UPSERT INTO events (device_id, ts, event_id, type, data) VALUES ($1, $2, $3, $4, $5)",
        )
        .bind(device_id)
        .bind(ts(e.t))
        .bind(event_uuid(device_id, e))
        .bind(&e.kind)
        .bind(e.data.to_string())
        .execute(&self.db)
        .await?;
        Ok(())
    }

    /// Newest first, from the last 62 days.
    pub async fn recent_events(&self, device_id: &str, limit: i32) -> Result<Vec<EventRow>> {
        Ok(sqlx::query_as(
            "SELECT ts, type, data FROM events WHERE device_id = $1 AND ts >= $2 ORDER BY ts DESC LIMIT $3",
        )
        .bind(device_id)
        .bind(ts(domain::time::now() - 62 * 86400))
        .bind(limit as i64)
        .fetch_all(&self.db)
        .await?)
    }

    pub async fn upsert_rollup(&self, r: &RollupRow) -> Result<()> {
        sqlx::query(&format!(
            "UPSERT INTO rollups ({ROLLUP_COLS}) VALUES ($1, $2, $3, $4, $5, $6, $7, $8, $9, $10, $11, $12)"
        ))
        .bind(&r.device_id)
        .bind(r.bucket)
        .bind(r.n)
        .bind(r.p)
        .bind(r.pe)
        .bind(r.p_clear)
        .bind(r.dust)
        .bind(r.shade)
        .bind(r.wiring)
        .bind(r.unexplained)
        .bind(r.loss_sum)
        .bind(r.loss_n)
        .execute(&self.db)
        .await?;
        Ok(())
    }

    /// 15-minute buckets in [t0, t1), oldest first.
    pub async fn rollups(&self, device_id: &str, t0: i64, t1: i64) -> Result<Vec<RollupRow>> {
        Ok(sqlx::query_as(&format!(
            "SELECT {ROLLUP_COLS} FROM rollups WHERE device_id = $1 AND bucket >= $2 AND bucket < $3 ORDER BY bucket"
        ))
        .bind(device_id)
        .bind(ts(t0))
        .bind(ts(t1))
        .fetch_all(&self.db)
        .await?)
    }

    pub async fn upsert_loss_hour(&self, r: &LossHourRow) -> Result<()> {
        sqlx::query(
            "UPSERT INTO loss_hourly (device_id, hour, n, loss_sum) VALUES ($1, $2, $3, $4)",
        )
        .bind(&r.device_id)
        .bind(r.hour)
        .bind(r.n)
        .bind(r.loss_sum)
        .execute(&self.db)
        .await?;
        Ok(())
    }

    /// Hours from `t0` on, oldest first.
    pub async fn loss_hours(&self, device_id: &str, t0: i64) -> Result<Vec<LossHourRow>> {
        Ok(sqlx::query_as(
            "SELECT device_id, hour, n, loss_sum FROM loss_hourly WHERE device_id = $1 AND hour >= $2 ORDER BY hour",
        )
        .bind(device_id)
        .bind(ts(t0))
        .fetch_all(&self.db)
        .await?)
    }

    pub async fn upsert_state(&self, r: &DeviceStateRow) -> Result<()> {
        sqlx::query(&format!(
            "UPSERT INTO device_state ({STATE_COLS}) VALUES ($1, $2, $3, $4, $5, $6, $7, $8, $9, $10, $11, $12, $13, $14)"
        ))
        .bind(&r.device_id)
        .bind(r.last_seen)
        .bind(&r.verdict)
        .bind(r.confidence)
        .bind(&r.action)
        .bind(&r.robot)
        .bind(r.pr)
        .bind(r.loss_pct)
        .bind(r.p)
        .bind(r.pe)
        .bind(r.kwh_today)
        .bind(r.kwh_lost_today)
        .bind(r.day)
        .bind(&r.sensors)
        .execute(&self.db)
        .await?;
        Ok(())
    }

    pub async fn state(&self, device_id: &str) -> Result<Option<DeviceStateRow>> {
        Ok(sqlx::query_as(&format!(
            "SELECT {STATE_COLS} FROM device_state WHERE device_id = $1"
        ))
        .bind(device_id)
        .fetch_optional(&self.db)
        .await?)
    }

    pub async fn upsert_attachment(&self, r: &AttachmentRow) -> Result<()> {
        sqlx::query(
            "UPSERT INTO attachments (dock_id, slot, kind, serial, status, first_seen, last_seen) \
             VALUES ($1, $2, $3, $4, $5, $6, $7)",
        )
        .bind(&r.dock_id)
        .bind(&r.slot)
        .bind(&r.kind)
        .bind(&r.serial)
        .bind(&r.status)
        .bind(r.first_seen)
        .bind(r.last_seen)
        .execute(&self.db)
        .await?;
        Ok(())
    }

    pub async fn attachments(&self, dock_id: &str) -> Result<Vec<AttachmentRow>> {
        Ok(sqlx::query_as(
            "SELECT dock_id, slot, kind, serial, status, first_seen, last_seen FROM attachments WHERE dock_id = $1 ORDER BY slot",
        )
        .bind(dock_id)
        .fetch_all(&self.db)
        .await?)
    }
}

/// A stable id for an event: a v1-shaped uuid whose time is the event's and
/// whose other bits are a hash of (device, time, type, data). The same event
/// delivered twice gets the same id.
pub fn event_uuid(device_id: &str, e: &domain::DeviceEvent) -> uuid::Uuid {
    let digest = domain::auth::sha256_hex(&format!("{device_id}|{}|{}|{}", e.t, e.kind, e.data));
    let x = u64::from_str_radix(&digest[..16], 16)
        .expect("hex")
        .to_be_bytes();
    let node = [x[0], x[1], x[2], x[3], x[4], x[5]];
    let ctx = uuid::Timestamp::from_unix(uuid::NoContext, e.t.max(0) as u64, 0);
    let id = uuid::Uuid::new_v1(ctx, &node);
    let mut b = *id.as_bytes();
    b[8] = (b[8] & 0xC0) | (x[6] & 0x3F);
    b[9] = x[7];
    uuid::Uuid::from_bytes(b)
}
