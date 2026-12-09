mod accounts;
mod alerts;
mod edit;
mod firmware;
pub mod ingest;
mod pairing;
mod sites;
mod stream;

use crate::state::AppState;
use axum::extract::{DefaultBodyLimit, State};
use axum::routing::{delete, get, patch, post};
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
        .route("/v1/device/mqtt", post(pairing::mqtt_cert))
        // factory
        .route("/v1/provision", post(pairing::provision))
        // people and orgs
        .route("/v1/auth/signup", post(accounts::signup))
        .route("/v1/auth/login", post(accounts::login))
        .route("/v1/auth/logout", post(accounts::logout))
        .route("/v1/me", get(accounts::me).patch(accounts::patch_me))
        .route("/v1/orgs", post(accounts::create_org))
        .route("/v1/org", get(accounts::org).patch(accounts::patch_org))
        .route(
            "/v1/org/members/{id}",
            patch(accounts::patch_member).delete(accounts::delete_member),
        )
        .route("/v1/org/invites", post(accounts::create_invite))
        .route("/v1/org/invites/{id}", delete(accounts::delete_invite))
        .route("/v1/invites/{code}", get(accounts::peek_invite))
        .route("/v1/invites/{code}/accept", post(accounts::accept_invite))
        // console
        .route("/v1/claim", post(pairing::claim))
        .route("/v1/claim/{code}", get(pairing::peek))
        .route("/v1/sites", get(sites::list).post(sites::create))
        .route("/v1/sites/{id}", get(sites::detail).patch(edit::patch_site))
        .route("/v1/sites/{id}/cases/{case}/ack", post(edit::ack_case))
        .route("/v1/sites/{id}/cases/{case}/notes", post(edit::note_case))
        .route(
            "/v1/devices/{id}",
            get(sites::device)
                .patch(edit::patch_device)
                .delete(edit::delete_device),
        )
        .route(
            "/v1/devices/{id}/commands",
            get(edit::list_commands).post(edit::post_command),
        )
        .route(
            "/v1/devices/{id}/commands/{cmd}/cancel",
            post(edit::cancel_command),
        )
        .route("/v1/org/alerts", get(alerts::get).patch(alerts::save))
        .route("/v1/org/alerts/test", post(alerts::test))
        .route("/v1/firmware", get(firmware::list))
        .route(
            "/v1/firmware/{kind}/{version}",
            post(firmware::upload)
                .delete(firmware::remove)
                .layer(DefaultBodyLimit::max(domain::firmware::MAX_IMAGE + 4096)),
        )
        .route(
            "/v1/devices/{id}/firmware",
            post(firmware::start).delete(firmware::cancel),
        )
        .route("/v1/device/firmware/{version}", get(firmware::download))
        .route("/v1/stream", get(stream::sse))
        .layer(DefaultBodyLimit::max(1024 * 1024))
        .layer(CorsLayer::permissive())
        .layer(TraceLayer::new_for_http())
        .with_state(app)
}

async fn health(State(app): State<AppState>) -> Json<serde_json::Value> {
    let db = app.store().ping().await.is_ok();
    let nats = matches!(
        app.ctx.bus.client.connection_state(),
        async_nats::connection::State::Connected
    );
    Json(
        serde_json::json!({ "ok": db && nats, "db": db, "nats": nats, "version": env!("CARGO_PKG_VERSION") }),
    )
}
