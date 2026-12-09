use crate::error::{ApiError, ApiResult};
use axum::http::HeaderMap;
use std::collections::HashMap;
use std::sync::Arc;
use std::time::{Duration, Instant};
use tokio::sync::RwLock;

const CACHE_TTL: Duration = Duration::from_secs(60);

#[derive(Clone)]
pub struct AppState {
    pub ctx: workers::Ctx,
    pub master: Arc<Vec<u8>>,
    pub provision_token: Option<Arc<String>>,
    pub console_url: Arc<String>,
    devices: Arc<RwLock<HashMap<String, (store::DeviceRow, Instant)>>>,
    tokens: Arc<RwLock<HashMap<String, (String, Instant)>>>,
}

impl AppState {
    pub fn new(
        ctx: workers::Ctx,
        master: Vec<u8>,
        provision_token: Option<String>,
        console_url: String,
    ) -> Self {
        Self {
            ctx,
            master: Arc::new(master),
            provision_token: provision_token.filter(|t| !t.is_empty()).map(Arc::new),
            console_url: Arc::new(console_url),
            devices: Default::default(),
            tokens: Default::default(),
        }
    }

    pub fn store(&self) -> &store::Store {
        &self.ctx.store
    }

    /// Device row, cached for a minute (ingest hits this every few seconds).
    pub async fn device(&self, id: &str) -> ApiResult<Option<store::DeviceRow>> {
        if let Some((d, at)) = self.devices.read().await.get(id)
            && at.elapsed() < CACHE_TTL
        {
            return Ok(Some(d.clone()));
        }
        let d = self.store().device(id).await?;
        if let Some(d) = &d {
            self.devices
                .write()
                .await
                .insert(id.to_owned(), (d.clone(), Instant::now()));
        }
        Ok(d)
    }

    pub async fn forget_device(&self, id: &str) {
        self.devices.write().await.remove(id);
    }

    pub fn device_key(&self, d: &store::DeviceRow) -> String {
        domain::auth::derive_device_key(&self.master, &d.device_id, d.key_ver.unwrap_or(1))
    }

    /// Authenticate a device request: HMAC signature (v2) or legacy key (v1).
    pub async fn auth_device(&self, h: &HeaderMap, body: &[u8]) -> ApiResult<store::DeviceRow> {
        let get = |k: &str| h.get(k).and_then(|v| v.to_str().ok()).unwrap_or("");
        let id = get("x-device-id");
        if !domain::auth::valid_device_id(id) {
            return Err(ApiError::unauthorized("Missing or malformed x-device-id."));
        }
        let Some(dev) = self.device(id).await? else {
            return Err(ApiError::unauthorized(
                "Unknown device. Provision it first.",
            ));
        };
        if dev.revoked == Some(true) {
            return Err(ApiError::unauthorized("This device has been revoked."));
        }
        let key = self.device_key(&dev);
        let (sig, ts) = (get("x-sig"), get("x-ts"));
        if !sig.is_empty() {
            let ts: i64 = ts
                .parse()
                .map_err(|_| ApiError::unauthorized("Bad x-ts."))?;
            domain::auth::verify(&key, ts, body, sig, domain::time::now())
                .map_err(|e| ApiError::unauthorized(format!("Signature rejected: {e}.")))?;
        } else if !domain::auth::legacy_key_ok(&key, get("x-device-key")) {
            return Err(ApiError::unauthorized("Bad signature or key."));
        }
        Ok(dev)
    }

    /// Console request: `Authorization: Bearer <token>` → org id.
    pub async fn auth_console(&self, h: &HeaderMap) -> ApiResult<String> {
        let tok = bearer(h).ok_or_else(|| ApiError::unauthorized("Missing bearer token."))?;
        if let Some((org, at)) = self.tokens.read().await.get(tok)
            && at.elapsed() < CACHE_TTL
        {
            return Ok(org.clone());
        }
        let org = self
            .store()
            .token_org(tok)
            .await?
            .ok_or_else(|| ApiError::unauthorized("Unknown token."))?;
        self.tokens
            .write()
            .await
            .insert(tok.to_owned(), (org.clone(), Instant::now()));
        Ok(org)
    }

    pub fn auth_provision(&self, h: &HeaderMap) -> ApiResult<()> {
        let Some(expected) = &self.provision_token else {
            return Err(ApiError::new(
                axum::http::StatusCode::FORBIDDEN,
                "Provisioning is disabled (PROVISION_TOKEN unset).",
            ));
        };
        let given = bearer(h).unwrap_or("");
        if domain::auth::legacy_key_ok(expected, given) {
            Ok(())
        } else {
            Err(ApiError::unauthorized("Bad provisioning token."))
        }
    }
}

fn bearer(h: &HeaderMap) -> Option<&str> {
    h.get("authorization")?
        .to_str()
        .ok()?
        .strip_prefix("Bearer ")
        .map(str::trim)
}
