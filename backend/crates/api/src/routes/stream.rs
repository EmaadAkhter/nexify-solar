//! GET /v1/stream: Server-Sent Events for the org's console.
//!
//! Every time a dock's state changes (`live.state.<dev>` on NATS) the client
//! gets a `site` event carrying that site's fresh summary, the same shape as
//! one row of GET /v1/sites, so the fleet page can update the row in place.
//! The console's server route proxies this, so the token never reaches the
//! browser.

use crate::error::ApiResult;
use crate::routes::sites;
use crate::state::AppState;
use axum::extract::State;
use axum::http::HeaderMap;
use axum::response::sse::{Event, KeepAlive, Sse};
use domain::account::Role;
use futures::{Stream, StreamExt};
use std::collections::HashMap;
use std::convert::Infallible;
use std::time::{Duration, Instant};

/// A site's summary is sent at most this often per connection.
const MIN_GAP: Duration = Duration::from_secs(2);

pub async fn sse(
    State(app): State<AppState>,
    h: HeaderMap,
) -> ApiResult<Sse<impl Stream<Item = Result<Event, Infallible>>>> {
    let p = app.auth_org(&h, Role::Viewer).await?;
    let org = p.org.clone();
    let sub = app
        .ctx
        .bus
        .client
        .subscribe(domain::subjects::LIVE_ALL)
        .await
        .map_err(anyhow::Error::from)?;
    // device → site in this org (None: not ours). Filled lazily, so a dock
    // claimed after the page opened shows up without a reconnect.
    struct St {
        sub: async_nats::Subscriber,
        app: AppState,
        org: String,
        owner: HashMap<String, Option<String>>,
        last_sent: HashMap<String, Instant>,
    }
    let st = St {
        sub,
        app,
        org,
        owner: HashMap::new(),
        last_sent: HashMap::new(),
    };
    let stream = futures::stream::unfold(st, |mut st| async move {
        loop {
            let m = st.sub.next().await?;
            let dev = m
                .subject
                .as_str()
                .rsplit('.')
                .next()
                .unwrap_or("")
                .to_owned();
            let site_id = match st.owner.get(&dev) {
                Some(s) => s.clone(),
                None => {
                    let s = st
                        .app
                        .store()
                        .device(&dev)
                        .await
                        .ok()
                        .flatten()
                        .filter(|d| d.org_id.as_deref() == Some(st.org.as_str()))
                        .and_then(|d| d.site_id);
                    st.owner.insert(dev, s.clone());
                    s
                }
            };
            let Some(site_id) = site_id else { continue };
            if st
                .last_sent
                .get(&site_id)
                .is_some_and(|t| t.elapsed() < MIN_GAP)
            {
                continue;
            }
            st.last_sent.insert(site_id.clone(), Instant::now());
            let Ok(Some(site)) = st.app.store().site(&site_id).await else {
                continue;
            };
            let Ok(sum) = sites::summary(&st.app, &site).await else {
                continue;
            };
            let Ok(data) = serde_json::to_string(&sum) else {
                continue;
            };
            return Some((Ok(Event::default().event("site").data(data)), st));
        }
    });
    Ok(Sse::new(stream).keep_alive(KeepAlive::default()))
}
