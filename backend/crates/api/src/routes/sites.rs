use crate::error::{ApiError, ApiResult};
use crate::routes::pairing::NewSite;
use crate::state::AppState;
use crate::views::{self, SiteSummary};
use axum::Json;
use axum::extract::{Path, Query, State};
use axum::http::HeaderMap;
use domain::Verdict;
use domain::account::Role;
use serde_json::{Value, json};

/// The dock that speaks for a site (first device of kind "dock").
async fn site_dock(app: &AppState, site_id: &str) -> ApiResult<Option<String>> {
    let devs = app.store().site_devices(site_id).await?;
    Ok(devs
        .iter()
        .find(|d| d.kind.as_deref() == Some("dock"))
        .or(devs.first())
        .map(|d| d.device_id.clone()))
}

pub(crate) async fn summary(app: &AppState, s: &store::SiteRow) -> ApiResult<SiteSummary> {
    let dock = site_dock(app, &s.site_id).await?;
    let st = match &dock {
        Some(d) => app.store().state(d).await?.unwrap_or_default(),
        None => Default::default(),
    };
    let verdict = Verdict::parse(st.verdict.as_deref().unwrap_or(""));
    let kw = s.system_kw.unwrap_or(0.02);
    let tariff = s.tariff_inr.unwrap_or(views::DEFAULT_TARIFF);
    let loss = st.loss_pct.unwrap_or(0.0);
    // Totals in state are for the day of its last reading; zero them on a new day.
    let today = domain::time::day(app.ctx.settings.local_day_start(domain::time::now()) + 43200);
    let fresh = st.day == Some(today);
    Ok(SiteSummary {
        id: s.site_id.clone(),
        name: s.name.clone().unwrap_or_default(),
        city: s.city.clone().unwrap_or_default(),
        system_kw: kw,
        installer: String::new(),
        live: !s.demo.unwrap_or(false),
        last_seen: st.last_seen.map(|t| t.timestamp_millis()),
        verdict,
        confidence: st.confidence.unwrap_or(0),
        action: st.action.clone().unwrap_or_else(|| "none".into()),
        reason: views::reason(verdict).into(),
        pr: st.pr,
        loss_pct: loss,
        kwh_today: if fresh {
            st.kwh_today.unwrap_or(0.0)
        } else {
            0.0
        },
        kwh_lost_today: if fresh {
            st.kwh_lost_today.unwrap_or(0.0)
        } else {
            0.0
        },
        inr_lost_per_day: if views::needs_attention(verdict) {
            kw * 4.6 * (loss / 100.0) * tariff
        } else {
            0.0
        },
        robot: st.robot.clone().unwrap_or_else(|| "docked".into()),
        next_clean_at: None,
        device_id: dock,
    })
}

pub async fn list(State(app): State<AppState>, h: HeaderMap) -> ApiResult<Json<Vec<SiteSummary>>> {
    let p = app.auth_org(&h, Role::Viewer).await?;
    let org = p.org.clone();
    let sites = app.store().sites(&org).await?;
    let mut out = Vec::with_capacity(sites.len());
    // With the simulator off, its demo sites disappear from the console.
    let show_demo = app.ctx.settings.simulator;
    for s in sites
        .iter()
        .filter(|s| show_demo || !s.demo.unwrap_or(false))
    {
        out.push(summary(&app, s).await?);
    }
    Ok(Json(out))
}

pub async fn insert_site(app: &AppState, org: &str, ns: NewSite) -> ApiResult<String> {
    let name = ns.name.trim();
    if name.is_empty() || name.len() > 80 {
        return Err(ApiError::bad("Site name must be 1–80 characters."));
    }
    let slug: String = name
        .to_lowercase()
        .chars()
        .map(|c| if c.is_ascii_alphanumeric() { c } else { '-' })
        .collect::<String>()
        .split('-')
        .filter(|s| !s.is_empty())
        .collect::<Vec<_>>()
        .join("-");
    let suffix = &domain::auth::new_token()[..6];
    let site_id = format!("{}-{suffix}", &slug[..slug.len().min(32)]);
    app.store()
        .put_site(&store::SiteRow {
            site_id: site_id.clone(),
            org_id: Some(org.to_owned()),
            name: Some(name.to_owned()),
            city: Some(ns.city),
            lat: ns.lat,
            lon: ns.lon,
            system_kw: ns.system_kw,
            tariff_inr: ns.tariff_inr,
            demo: None,
        })
        .await?;
    Ok(site_id)
}

pub async fn create(
    State(app): State<AppState>,
    h: HeaderMap,
    Json(ns): Json<NewSite>,
) -> ApiResult<Json<Value>> {
    let p = app.auth_org(&h, Role::Admin).await?;
    let org = p.org.clone();
    let id = insert_site(&app, &org, ns).await?;
    Ok(Json(json!({ "ok": true, "id": id })))
}

/// The day the console shows by default: today, or yesterday before 09:00 local.
fn default_day(app: &AppState, now: i64) -> i64 {
    let start = app.ctx.settings.local_day_start(now);
    if now - start < 9 * 3600 {
        start - 86400
    } else {
        start
    }
}

/// Raw readings are kept 180 days; older days have nothing to show.
const MAX_DAYS_BACK: i64 = 180;

#[derive(serde::Deserialize, Default)]
pub struct DayQuery {
    /// Local date, YYYY-MM-DD.
    pub day: Option<String>,
}

/// Start of the requested local day, checked against what is stored.
fn chosen_day(app: &AppState, q: &DayQuery, now: i64) -> ApiResult<i64> {
    let Some(d) = q.day.as_deref().filter(|d| !d.is_empty()) else {
        return Ok(default_day(app, now));
    };
    let date = chrono::NaiveDate::parse_from_str(d, "%Y-%m-%d")
        .map_err(|_| ApiError::bad("day must be YYYY-MM-DD."))?;
    let off = app.ctx.settings.tz_offset_min * 60;
    let start = date
        .and_hms_opt(0, 0, 0)
        .expect("midnight")
        .and_utc()
        .timestamp()
        - off;
    let today = app.ctx.settings.local_day_start(now);
    if start > today {
        return Err(ApiError::bad("That day has not happened yet."));
    }
    if start < today - MAX_DAYS_BACK * 86400 {
        return Err(ApiError::bad("Readings are kept for 180 days."));
    }
    Ok(start)
}

pub async fn detail(
    State(app): State<AppState>,
    h: HeaderMap,
    Path(id): Path<String>,
    Query(q): Query<DayQuery>,
) -> ApiResult<Json<Value>> {
    let p = app.auth_org(&h, Role::Viewer).await?;
    let org = p.org.clone();
    let site = app
        .store()
        .site(&id)
        .await?
        .filter(|s| s.org_id.as_deref() == Some(org.as_str()))
        .ok_or_else(|| ApiError::not_found("Site not found."))?;
    let sum = summary(&app, &site).await?;
    let Some(dev) = sum.device_id.clone() else {
        return Ok(Json(json!({ "summary": sum, "empty": true })));
    };
    let st = app.store();
    let now = domain::time::now();
    let t0 = chosen_day(&app, &q, now)?;
    let t1 = (t0 + 86400).min(now);
    let is_today = t0 == app.ctx.settings.local_day_start(now);

    // Readings thinned to one per minute for the charts.
    let raw = st.readings(&dev, t0, t1).await?;
    let mut readings = Vec::with_capacity(1440);
    let mut last_min = i64::MIN;
    for r in &raw {
        if r.t / 60 != last_min {
            last_min = r.t / 60;
            readings.push(views::ReadingView::from(r));
        }
    }
    let (river, totals) = views::river(&st.rollups(&dev, t0, t1).await?);
    let today = t0;
    let tz = app.ctx.settings.tz_offset_min * 60;
    let sun = views::sun_clock(&st.loss_hours(&dev, today - 13 * 86400).await?, today, tz);

    let sweeps = st.recent_sweeps(&dev, 200, 1).await?;
    // The last sweep of the chosen day.
    let latest = st
        .sweeps_between(&dev, t0, t1, 1)
        .await?
        .first()
        .map(views::SweepView::from);
    // Baseline: the best sweep in the last month (closest to a clean panel).
    let baseline = sweeps
        .iter()
        .filter(|s| s.pexp.unwrap_or(0.0) > 0.0)
        .max_by(|a, b| {
            let q = |s: &domain::Sweep| s.pmax.unwrap_or(0.0) / s.pexp.unwrap_or(1.0);
            q(a).total_cmp(&q(b))
        })
        .map(views::SweepView::from);
    // One sweep per local day, the one nearest solar noon (11:30–14:00 local),
    // for the 14 days ending on the chosen day, oldest first.
    let mut iv_history: Vec<Value> = vec![];
    for k in (0..14).rev() {
        let d = today - k * 86400;
        let mut got = st.sweeps_between(&dev, d + 41400, d + 50400, 1).await?;
        if got.is_empty() {
            got = st
                .sweeps_between(&dev, d + 9 * 3600, d + 16 * 3600, 1)
                .await?;
        }
        if let Some(s) = got.into_iter().find(|s| !s.v.is_empty()) {
            iv_history.push(json!({ "t": s.t * 1000, "g": s.g.unwrap_or(0.0), "v": s.v, "i": s.i, "pmax": s.pmax.unwrap_or(0.0), "ff": s.ff.unwrap_or(0.0) }));
        }
    }
    let cases: Vec<views::CaseView> = st
        .cases(&id, 12)
        .await?
        .into_iter()
        .map(Into::into)
        .collect();
    let witnesses = views::witnesses(
        raw.iter().rev().find(|r| r.pr.is_some()).or(raw.last()),
        sum.verdict,
    );
    let attachments = st.attachments(&dev).await?;
    let devices = st.site_devices(&id).await?;
    // The box's pairing check code, so the installer can compare it with the box screen.
    let box_check = st
        .recent_events(&dev, 100)
        .await?
        .into_iter()
        .find(|e| e.r#type == "box_paired")
        .and_then(|e| e.data)
        .and_then(|d| serde_json::from_str::<Value>(&d).ok())
        .and_then(|d| d.get("check").and_then(|c| c.as_str()).map(str::to_owned));

    let mut v = serde_json::to_value(&sum).map_err(anyhow::Error::from)?;
    // On a past day the headline numbers are that day's.
    let day_info = json!({
        "date": domain::time::day(t0 + 43200).to_string(),
        "start": t0 * 1000,
        "end": t1 * 1000,
        "isToday": is_today,
        "oldest": domain::time::day(app.ctx.settings.local_day_start(now) - MAX_DAYS_BACK * 86400 + 43200).to_string(),
    });
    if !is_today && let Value::Object(o) = &mut v {
        let made = totals.actual;
        let lost = totals.dust + totals.shade + totals.wiring + totals.unexplained;
        let day_loss = if made + lost > 0.0 {
            lost / (made + lost) * 100.0
        } else {
            0.0
        };
        if let Some(last) = raw.iter().rev().find(|r| r.pr.is_some()) {
            o.insert("verdict".into(), json!(last.vd));
            o.insert("confidence".into(), json!(last.cf.unwrap_or(0)));
            o.insert(
                "action".into(),
                json!(last.ac.clone().unwrap_or_else(|| "none".into())),
            );
            o.insert("reason".into(), json!(views::reason(last.vd)));
            o.insert("pr".into(), json!(last.pr));
        }
        o.insert("kwhToday".into(), json!(made));
        o.insert("kwhLostToday".into(), json!(lost));
        o.insert("lossPct".into(), json!(day_loss));
        // What that day's faults actually cost (weather and unclear excluded).
        let fault_kwh = totals.dust + totals.shade + totals.wiring;
        o.insert(
            "inrLostPerDay".into(),
            json!(fault_kwh * site.tariff_inr.unwrap_or(views::DEFAULT_TARIFF)),
        );
    }
    let extra = json!({
        "unit": "W",
        "readings": readings,
        "river": river,
        "riverTotalsKwh": totals,
        "sweep": latest,
        "baseline": baseline,
        "sunClock": sun,
        "witnesses": witnesses,
        "cases": cases,
        "robotProgress": match sum.robot.as_str() {
            "dry_out" => 20,
            "dry_back" => 45,
            "checking" => 55,
            "mist_out" => 75,
            "mist_back" => 90,
            "homing" => 95,
            _ => 0,
        },
        "tariff": site.tariff_inr.unwrap_or(views::DEFAULT_TARIFF),
        "devices": devices,
        "attachments": attachments,
        "boxCheck": box_check,
        "ivHistory": iv_history,
        "day": day_info,
        "lat": site.lat,
        "lon": site.lon,
    });
    if let (Value::Object(a), Value::Object(b)) = (&mut v, extra) {
        a.extend(b);
    }
    Ok(Json(v))
}

pub async fn device(
    State(app): State<AppState>,
    h: HeaderMap,
    Path(id): Path<String>,
) -> ApiResult<Json<Value>> {
    let p = app.auth_org(&h, Role::Viewer).await?;
    let org = p.org.clone();
    let dev = app
        .store()
        .device(&id)
        .await?
        .filter(|d| d.org_id.as_deref() == Some(org.as_str()))
        .ok_or_else(|| ApiError::not_found("Device not found."))?;
    let state = app.store().state(&id).await?;
    let attachments = app.store().attachments(&id).await?;
    let events = app.store().recent_events(&id, 50).await?;
    Ok(Json(
        json!({ "device": dev, "state": state, "attachments": attachments, "events": events }),
    ))
}
