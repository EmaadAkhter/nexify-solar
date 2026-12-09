//! GET /v1/stream: Server-Sent Events with live device state for the org.
//! The console's server route proxies this, so the token never reaches the
//! browser.

use crate::error::ApiResult;
use crate::state::AppState;
use axum::extract::State;
use axum::http::HeaderMap;
use axum::response::sse::{Event, KeepAlive, Sse};
use futures::{Stream, StreamExt};
use std::collections::HashSet;
use std::convert::Infallible;

pub async fn sse(
    State(app): State<AppState>,
    h: HeaderMap,
) -> ApiResult<Sse<impl Stream<Item = Result<Event, Infallible>>>> {
    let org = app.auth_console(&h).await?;
    let mut devices = HashSet::new();
    for s in app.store().sites(&org).await? {
        for d in app.store().site_devices(&s.site_id).await? {
            devices.insert(d.device_id);
        }
    }
    let sub = app
        .ctx
        .bus
        .client
        .subscribe(domain::subjects::LIVE_ALL)
        .await
        .map_err(anyhow::Error::from)?;
    let stream = sub.filter_map(move |m| {
        let dev = m
            .subject
            .as_str()
            .rsplit('.')
            .next()
            .unwrap_or("")
            .to_owned();
        let ok = devices.contains(&dev);
        async move {
            ok.then(|| {
                Ok(Event::default()
                    .event("state")
                    .data(String::from_utf8_lossy(&m.payload)))
            })
        }
    });
    Ok(Sse::new(stream).keep_alive(KeepAlive::default()))
}
