mod ingest;
mod pairing;
mod sites;
mod stream;

use crate::state::AppState;
use axum::extract::{DefaultBodyLimit, State};
use axum::routing::{get, post};
use axum::{Json, Router};
use tower_http::cors::CorsLayer;
use tower_http::trace::TraceLayer;

pub fn router(app: AppState) -> Router {
    Router::new()
        .route("/v1/health", get(health))
        // devices
        .route("/v1/ingest", post(ingest::ingest))
        .route("/v1/device/claim-code", post(pairing::claim_code))
        .route("/v1/device/whoami", post(pairing::whoami))
        // factory
        .route("/v1/provision", post(pairing::provision))
        // console
        .route("/v1/claim", post(pairing::claim))
        .route("/v1/claim/{code}", get(pairing::peek))
        .route("/v1/sites", get(sites::list).post(sites::create))
        .route("/v1/sites/{id}", get(sites::detail))
        .route("/v1/devices/{id}", get(sites::device))
        .route("/v1/stream", get(stream::sse))
        .layer(DefaultBodyLimit::max(1024 * 1024))
        .layer(CorsLayer::permissive())
        .layer(TraceLayer::new_for_http())
        .with_state(app)
}

async fn health(State(app): State<AppState>) -> Json<serde_json::Value> {
    let scylla = app.store().ping().await.is_ok();
    let nats = matches!(
        app.ctx.bus.client.connection_state(),
        async_nats::connection::State::Connected
    );
    Json(
        serde_json::json!({ "ok": scylla && nats, "scylla": scylla, "nats": nats, "version": env!("CARGO_PKG_VERSION") }),
    )
}
