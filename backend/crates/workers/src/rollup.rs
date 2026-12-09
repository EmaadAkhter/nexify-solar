//! Rollup: keeps the read-side tables the console needs fresh.
//!
//! For every 15-minute bucket that received new readings it re-reads that
//! bucket's raw readings and rewrites its loss-river row, then rebuilds the
//! hour's sun-clock cell from its four buckets, and the device's latest state. Recomputing from the raw rows (rather
//! than adding increments) makes it idempotent: redelivery or a restart can
//! never double-count. Messages are acked only after their flush succeeds.

use crate::{Ctx, writer::Written};
use anyhow::Result;
use domain::loss::Agg;
use domain::time::{BUCKET_S, bucket, hour};
use futures::StreamExt;
use std::collections::{BTreeMap, BTreeSet};
use std::time::Duration;

pub async fn run(ctx: Ctx) -> Result<()> {
    let filter = domain::subjects::server_event("written", "*");
    let mut msgs = ctx
        .bus
        .consumer(domain::subjects::STREAM_SERVER, "rollup", &filter)
        .await?;
    let mut tick = tokio::time::interval(Duration::from_millis(ctx.settings.flush_ms));
    let mut dirty: BTreeMap<String, BTreeSet<i64>> = BTreeMap::new();
    let mut pending = vec![];
    tracing::info!("rollup listening");
    loop {
        tokio::select! {
            m = msgs.next() => {
                let Some(m) = m else { break };
                let m = m.map_err(|e| anyhow::anyhow!(e))?;
                if let Ok(w) = serde_json::from_slice::<Written>(&m.payload)
                    && w.kind == 'r' {
                        dirty.entry(w.device_id).or_default().insert(bucket(w.t));
                    }
                pending.push(m);
                if pending.len() >= 2000 { tick.reset_immediately(); }
            }
            _ = tick.tick() => {
                if pending.is_empty() { continue; }
                let work = std::mem::take(&mut dirty);
                let mut failed = BTreeMap::new();
                for (dev, hours) in work {
                    if let Err(e) = flush_device(&ctx, &dev, &hours).await {
                        tracing::error!(device = %dev, "rollup failed: {e:#}");
                        failed.insert(dev, hours);
                    }
                }
                if failed.is_empty() {
                    for m in pending.drain(..) { m.ack().await.map_err(|e| anyhow::anyhow!(e))?; }
                } else {
                    // Keep the work; messages stay un-acked and will be redelivered too.
                    dirty = failed;
                    pending.clear();
                }
            }
        }
    }
    Ok(())
}

pub async fn flush_device(ctx: &Ctx, dev: &str, buckets: &BTreeSet<i64>) -> Result<()> {
    let mut latest: Option<domain::Reading> = None;
    let mut hours = BTreeSet::new();
    for &b in buckets {
        let rs = ctx.store.readings(dev, b, b + BUCKET_S).await?;
        let mut agg = Agg::default();
        for r in &rs {
            agg.add(r);
        }
        let m = agg.mean();
        ctx.store
            .upsert_rollup(&store::RollupRow {
                device_id: dev.to_owned(),
                bucket: store::ts(b),
                n: agg.n,
                p: m.p,
                pe: m.pe,
                p_clear: m.p_clear,
                dust: m.dust,
                shade: m.shade,
                wiring: m.wiring,
                unexplained: m.unexplained,
                loss_sum: agg.loss_sum,
                loss_n: agg.loss_n,
            })
            .await?;
        hours.insert(hour(b));
        if let Some(last) = rs.last()
            && latest.as_ref().is_none_or(|l| last.t > l.t)
        {
            latest = Some(last.clone());
        }
    }
    // Sun clock: the hour's four buckets, added up.
    for h in hours {
        let rows = ctx.store.rollups(dev, h, h + 3600).await?;
        let (n, sum) = rows
            .iter()
            .fold((0, 0.0), |(n, s), r| (n + r.loss_n, s + r.loss_sum));
        if n > 0 {
            ctx.store
                .upsert_loss_hour(&store::LossHourRow {
                    device_id: dev.to_owned(),
                    hour: store::ts(h),
                    n,
                    loss_sum: sum,
                })
                .await?;
        }
    }
    if let Some(r) = latest {
        update_state(ctx, dev, &r).await?;
    }
    Ok(())
}

/// Energy (kWh) made and lost to faults since local midnight.
pub async fn energy_today(ctx: &Ctx, dev: &str, now: i64) -> Result<(f64, f64)> {
    let t0 = ctx.settings.local_day_start(now);
    let rows = ctx.store.rollups(dev, t0, now + BUCKET_S).await?;
    let (mut made, mut lost) = (0.0, 0.0);
    for r in rows {
        // Mean watts × the time the bucket actually covers.
        let hours = ((r.n as i64 * ctx.settings.sample_s).min(BUCKET_S)) as f64 / 3600.0;
        made += r.p * hours / 1000.0;
        lost += (r.dust + r.shade + r.wiring + r.unexplained) * hours / 1000.0;
    }
    Ok((made, lost))
}

async fn update_state(ctx: &Ctx, dev: &str, r: &domain::Reading) -> Result<()> {
    let prev = ctx.store.state(dev).await?.unwrap_or_default();
    if prev.last_seen.is_some_and(|t| t.timestamp() > r.t) {
        return Ok(()); // an older hour was re-processed; keep the newer state
    }
    let (kwh, lost) = energy_today(ctx, dev, r.t).await?;
    // At night (or before the first verdict) the dock has nothing new to say
    // about the panel: keep the last daytime verdict and loss, so the fleet
    // does not turn grey every evening.
    let dark = matches!(r.vd, domain::Verdict::LowLight | domain::Verdict::Starting)
        && prev.verdict.is_some()
        && r.rb.as_deref().is_none_or(|x| x == "docked");
    let row = store::DeviceStateRow {
        device_id: dev.to_owned(),
        last_seen: Some(store::ts(r.t)),
        verdict: if dark {
            prev.verdict.clone()
        } else {
            Some(r.vd.as_str().to_owned())
        },
        confidence: if dark { prev.confidence } else { r.cf },
        // After a clean in the dusk window the result is known next morning.
        action: if dark {
            prev.action.clone().map(|a| {
                if a == "cleaning" {
                    "verifying".into()
                } else {
                    a
                }
            })
        } else {
            r.ac.clone()
        },
        robot: r.rb.clone(),
        pr: if dark { prev.pr } else { r.pr.map(f64::from) },
        loss_pct: if dark {
            prev.loss_pct
        } else {
            r.lo.map(f64::from)
        },
        p: r.p.map(f64::from),
        pe: r.pe.map(f64::from),
        kwh_today: Some(kwh),
        kwh_lost_today: Some(lost),
        day: Some(domain::time::day(ctx.settings.local_day_start(r.t) + 43200)),
        sensors: prev.sensors,
    };
    ctx.store.upsert_state(&row).await?;
    let _ = ctx
        .bus
        .notify(
            domain::subjects::live_state(dev),
            &serde_json::json!({ "device_id": dev, "t": r.t, "verdict": r.vd, "p": r.p, "pr": r.pr }),
        )
        .await;
    Ok(())
}
