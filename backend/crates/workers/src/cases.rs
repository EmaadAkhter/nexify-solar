//! Cases: turns the dock's events into case files a site manager can read:
//! "Dust detected → robot started → docked → output came back: resolved".
//! Writes `cases_by_site`; idempotent (case ids come from the opening event
//! and a step is never added twice).

use crate::Ctx;
use anyhow::Result;
use domain::{DeviceEvent, Item, Telemetry};
use futures::StreamExt;
use serde::{Deserialize, Serialize};

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct Step {
    pub t: i64, // ms, like the console
    pub text: String,
}

pub async fn run(ctx: Ctx) -> Result<()> {
    let filter = domain::subjects::event("*");
    let mut msgs = ctx
        .bus
        .consumer(domain::subjects::STREAM_TELEMETRY, "cases", &filter)
        .await?;
    tracing::info!("cases listening");
    while let Some(msg) = msgs.next().await {
        let msg = msg.map_err(|e| anyhow::anyhow!(e))?;
        if let Ok(Telemetry {
            device_id,
            item: Item::Event(e),
            ..
        }) = serde_json::from_slice(&msg.payload)
            && let Err(err) = handle(&ctx, &device_id, &e).await
        {
            tracing::error!(device = %device_id, "case update failed: {err:#}");
            continue;
        }
        msg.ack().await.map_err(|e| anyhow::anyhow!(e))?;
    }
    Ok(())
}

fn pct(v: Option<&serde_json::Value>) -> String {
    v.and_then(|x| x.as_f64())
        .map_or("—".into(), |x| format!("{:.0}%", x * 100.0))
}

/// What an event does to the case list.
#[derive(Debug, PartialEq)]
pub enum Effect {
    Open {
        cause: String,
        title: String,
        step: String,
    },
    /// Append to the open case; open a "Cleaning run" case if there is none.
    Step {
        text: String,
        open_if_none: bool,
        /// The open case of this cause gets the step (cleans → dust, repairs → wiring).
        cause: Option<&'static str>,
        close: Option<&'static str>,
    },
    None,
}

pub fn effect(e: &DeviceEvent) -> Effect {
    let d = &e.data;
    let s = |k: &str| d.get(k).and_then(|v| v.as_str()).unwrap_or("").to_owned();
    match e.kind.as_str() {
        "verdict" => {
            let to = s("to");
            if ["dust", "shade", "wiring", "ref_fault"].contains(&to.as_str()) {
                Effect::Open {
                    title: format!("{} detected", to.replace('_', " ")),
                    step: s("reason"),
                    cause: to,
                }
            } else {
                Effect::None
            }
        }
        "clean_abort" => Effect::Step {
            text: format!("Robot stopped: {}.", s("reason").to_lowercase()),
            open_if_none: false,
            cause: Some("dust"),
            close: None,
        },
        "clean_start" => Effect::Step {
            text: format!(
                "Robot started ({}). PR before: {}.",
                match s("trigger").as_str() {
                    "console" => "asked from the console".to_owned(),
                    t => t.to_owned(),
                },
                pct(d.get("pr"))
            ),
            open_if_none: true,
            cause: Some("dust"),
            close: None,
        },
        "clean_done" => Effect::Step {
            text: format!(
                "Robot docked after {} s{}.",
                d.get("duration_s")
                    .and_then(|v| v.as_i64())
                    .map_or("?".into(), |x| x.to_string()),
                if d.get("aborted").and_then(|v| v.as_bool()) == Some(true) {
                    ", stopped part-way: the dust is still there"
                } else if d.get("misted").and_then(|v| v.as_bool()) == Some(true) {
                    ", with a mist pass"
                } else {
                    ", dry only"
                }
            ),
            open_if_none: false,
            cause: Some("dust"),
            close: None,
        },
        "recovery" => {
            let ok = d.get("recovered").and_then(|v| v.as_bool()) == Some(true);
            Effect::Step {
                text: if ok {
                    format!(
                        "Output came back: PR {} → {}. Dust confirmed.",
                        pct(d.get("pre_pr")),
                        pct(d.get("post_pr"))
                    )
                } else {
                    format!(
                        "Output did not come back (PR {}). The cause was not dust.",
                        pct(d.get("post_pr"))
                    )
                },
                open_if_none: false,
                cause: Some("dust"),
                close: Some(if ok { "resolved" } else { "revised" }),
            }
        }
        "service" => Effect::Step {
            text: format!(
                "{} Output back to {}.",
                s("note").trim_end_matches('.').to_owned() + ".",
                pct(d.get("post_pr"))
            ),
            open_if_none: false,
            cause: Some("wiring"),
            close: Some("resolved"),
        },
        "robot_fault" => Effect::Open {
            cause: "uncertain".into(),
            title: "Robot stopped".into(),
            step: s("reason"),
        },
        _ => Effect::None,
    }
}

async fn handle(ctx: &Ctx, dev: &str, e: &DeviceEvent) -> Result<()> {
    let eff = effect(e);
    if eff == Effect::None {
        return Ok(());
    }
    let Some(site_id) = ctx.store.device(dev).await?.and_then(|d| d.site_id) else {
        return Ok(());
    };
    let cases = ctx.store.cases(&site_id, 30).await?;
    let mine: Vec<_> = cases
        .into_iter()
        .filter(|c| c.device_id.as_deref() == Some(dev) && c.outcome.as_deref() == Some("open"))
        .collect();
    let want = match &eff {
        Effect::Step { cause, .. } => *cause,
        Effect::Open { .. } => None,
        Effect::None => None,
    };
    // Newest open case of the cause the step belongs to.
    let open = match want {
        Some(c) => mine.iter().find(|x| x.cause.as_deref() == Some(c)).cloned(),
        None => mine.first().cloned(),
    };
    let tms = e.t * 1000;
    let new_case = |cause: &str, title: &str, steps: Vec<Step>| store::CaseRow {
        site_id: site_id.clone(),
        case_id: store::event_uuid(dev, e),
        device_id: Some(dev.to_owned()),
        opened: Some(store::ts(e.t)),
        cause: Some(cause.to_owned()),
        title: Some(title.to_owned()),
        outcome: Some("open".into()),
        steps: Some(serde_json::to_string(&steps).unwrap_or_else(|_| "[]".into())),
        acked_at: None,
        acked_by: None,
        notes: None,
    };
    match eff {
        Effect::Open { cause, title, step } => {
            // A repeat of the open case's cause is the same case, not a new one.
            if mine
                .iter()
                .any(|c| c.cause.as_deref() == Some(cause.as_str()))
            {
                return Ok(());
            }
            let row = new_case(
                &cause,
                &title,
                vec![Step {
                    t: tms,
                    text: step.clone(),
                }],
            );
            ctx.store.put_case(&row).await?;
            if domain::alert::needs_person(&cause) {
                let reason = if cause == "uncertain" {
                    "robot"
                } else {
                    cause.as_str()
                };
                let title = if cause == "uncertain" {
                    title
                } else {
                    capitalise(&title)
                };
                raise(ctx, dev, &row, reason, &title, &step, e.t).await?;
            }
        }
        Effect::Step {
            text,
            open_if_none,
            close,
            ..
        } => {
            let mut row = match open {
                Some(c) => c,
                None if open_if_none => new_case("dust", "Cleaning run", vec![]),
                None => return Ok(()),
            };
            let mut steps: Vec<Step> = row
                .steps
                .as_deref()
                .and_then(|s| serde_json::from_str(s).ok())
                .unwrap_or_default();
            if !steps.iter().any(|s| s.t == tms && s.text == text) {
                steps.push(Step { t: tms, text });
            }
            row.steps = Some(serde_json::to_string(&steps)?);
            let was_open = row.outcome.as_deref() == Some("open");
            if let Some(outcome) = close {
                row.outcome = Some(outcome.into());
            }
            ctx.store.put_case(&row).await?;
            if was_open && close == Some("revised") {
                let last = steps.last().map(|s| s.text.clone()).unwrap_or_default();
                raise(
                    ctx,
                    dev,
                    &row,
                    "revised",
                    "Cleaning did not bring the output back",
                    &last,
                    e.t,
                )
                .await?;
            }
        }
        Effect::None => {}
    }
    Ok(())
}

fn capitalise(s: &str) -> String {
    let mut c = s.chars();
    c.next()
        .map(|f| f.to_uppercase().collect::<String>() + c.as_str())
        .unwrap_or_default()
}

/// Tell the alerts worker a site needs a person. Old events (a replay) stay quiet.
async fn raise(
    ctx: &Ctx,
    dev: &str,
    case: &store::CaseRow,
    reason: &str,
    title: &str,
    detail: &str,
    t: i64,
) -> Result<()> {
    if chrono::Utc::now().timestamp() - t > domain::alert::FRESH_S {
        return Ok(());
    }
    let a = domain::alert::Alert {
        id: format!("{}:{reason}", case.case_id),
        device_id: dev.to_owned(),
        site_id: case.site_id.clone(),
        case_id: case.case_id.to_string(),
        reason: reason.to_owned(),
        title: title.to_owned(),
        detail: detail.to_owned(),
        t,
    };
    ctx.bus
        .publish(
            domain::subjects::server_event("alert", dev),
            Some(&a.id),
            &a,
        )
        .await
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    fn ev(kind: &str, data: serde_json::Value) -> DeviceEvent {
        DeviceEvent {
            t: 1_765_260_000,
            kind: kind.into(),
            data,
        }
    }

    #[test]
    fn verdict_to_dust_opens() {
        let e = effect(&ev(
            "verdict",
            json!({"from":"watching","to":"dust","reason":"twin cell low"}),
        ));
        assert_eq!(
            e,
            Effect::Open {
                cause: "dust".into(),
                title: "dust detected".into(),
                step: "twin cell low".into()
            }
        );
        assert_eq!(
            effect(&ev("verdict", json!({"to":"healthy"}))),
            Effect::None
        );
    }

    #[test]
    fn recovery_closes() {
        let Effect::Step { close, text, .. } = effect(&ev(
            "recovery",
            json!({"recovered":true,"pre_pr":0.8,"post_pr":0.97}),
        )) else {
            panic!()
        };
        assert_eq!(close, Some("resolved"));
        assert_eq!(text, "Output came back: PR 80% → 97%. Dust confirmed.");
    }
}
