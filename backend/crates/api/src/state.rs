use crate::error::{ApiError, ApiResult};
use axum::http::{HeaderMap, StatusCode};
use domain::account::Role;
use std::collections::HashMap;
use std::sync::Arc;
use std::time::{Duration, Instant};
use tokio::sync::RwLock;

const CACHE_TTL: Duration = Duration::from_secs(60);

type CachedSession = (Arc<Session>, Instant);

#[derive(Clone)]
pub struct AppState {
    pub ctx: workers::Ctx,
    pub master: Arc<Vec<u8>>,
    pub provision_token: Option<Arc<String>>,
    pub console_url: Arc<String>,
    /// The shared demo login (DEMO_EMAIL), whose password can't be changed.
    pub demo_email: Option<Arc<String>>,
    devices: Arc<RwLock<HashMap<String, (store::DeviceRow, Instant)>>>,
    tokens: Arc<RwLock<HashMap<String, (String, Instant)>>>,
    sessions: Arc<RwLock<HashMap<String, CachedSession>>>,
    /// Failed sign-ins per email: (count, first failure). Limits guessing.
    pub failures: Arc<std::sync::Mutex<HashMap<String, (u32, Instant)>>>,
    /// MQTT over TLS, when MQTT_URL is set (see mqtt.rs).
    pub mqtt: Option<Arc<crate::mqtt::Mqtt>>,
}

/// A signed-in person and the orgs they belong to.
#[derive(Debug, Clone)]
pub struct Session {
    pub user: store::UserRow,
    pub orgs: Vec<store::MembershipRow>,
}

/// Who is calling, in which org, with which role. Org API tokens act as an
/// owner with no user (the website's server uses one for the public demo).
#[derive(Debug, Clone)]
pub struct Principal {
    pub org: String,
    pub role: Role,
    pub user: Option<store::UserRow>,
}

impl Principal {
    pub fn require(&self, role: Role) -> ApiResult<()> {
        if self.role >= role {
            Ok(())
        } else {
            Err(ApiError::new(
                StatusCode::FORBIDDEN,
                format!(
                    "Your role ({}) cannot do this. Ask an {} of this organisation.",
                    self.role.as_str(),
                    if role == Role::Owner {
                        "owner"
                    } else {
                        "admin"
                    }
                ),
            ))
        }
    }

    /// The name recorded on acks, notes and commands.
    pub fn who(&self, fallback: Option<String>) -> String {
        match &self.user {
            Some(u) => u.name.clone(),
            None => fallback
                .map(|b| b.trim().chars().take(40).collect::<String>())
                .filter(|b| !b.is_empty())
                .unwrap_or_else(|| "Console".into()),
        }
    }
}

impl AppState {
    pub fn new(
        ctx: workers::Ctx,
        master: Vec<u8>,
        provision_token: Option<String>,
        console_url: String,
        demo_email: Option<String>,
    ) -> Self {
        Self {
            ctx,
            master: Arc::new(master),
            provision_token: provision_token.filter(|t| !t.is_empty()).map(Arc::new),
            console_url: Arc::new(console_url),
            demo_email: demo_email.map(Arc::new),
            devices: Default::default(),
            tokens: Default::default(),
            sessions: Default::default(),
            failures: Default::default(),
            mqtt: None,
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
        self.auth_signed(
            get("x-device-id"),
            get("x-ts"),
            get("x-sig"),
            get("x-device-key"),
            body,
        )
        .await
    }

    /// The same check for a message that did not come over HTTP (MQTT).
    pub async fn auth_signed(
        &self,
        id: &str,
        ts: &str,
        sig: &str,
        legacy_key: &str,
        body: &[u8],
    ) -> ApiResult<store::DeviceRow> {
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
        if !sig.is_empty() {
            let ts: i64 = ts
                .parse()
                .map_err(|_| ApiError::unauthorized("Bad x-ts."))?;
            domain::auth::verify(&key, ts, body, sig, domain::time::now())
                .map_err(|e| ApiError::unauthorized(format!("Signature rejected: {e}.")))?;
        } else if !domain::auth::legacy_key_ok(&key, legacy_key) {
            return Err(ApiError::unauthorized("Bad signature or key."));
        }
        Ok(dev)
    }

    /// Console request: `Authorization: Bearer <token>` with the role needed.
    /// A session token picks its org from `x-org` (default: the first one the
    /// person joined); an org API token is that org's owner.
    pub async fn auth_org(&self, h: &HeaderMap, need: Role) -> ApiResult<Principal> {
        let tok = bearer(h).ok_or_else(|| ApiError::unauthorized("Missing bearer token."))?;
        let p = if tok.starts_with(domain::account::SESSION_PREFIX) {
            let s = self.session(tok).await?;
            let want = h.get("x-org").and_then(|v| v.to_str().ok()).unwrap_or("");
            let m = if want.is_empty() {
                s.orgs.first()
            } else {
                s.orgs.iter().find(|m| m.org_id == want)
            }
            .ok_or_else(|| {
                ApiError::new(
                    StatusCode::FORBIDDEN,
                    if want.is_empty() {
                        "You are not in an organisation yet."
                    } else {
                        "You are not a member of that organisation."
                    },
                )
            })?;
            Principal {
                org: m.org_id.clone(),
                role: Role::parse(&m.role).unwrap_or(Role::Viewer),
                user: Some(s.user.clone()),
            }
        } else {
            Principal {
                org: self.token_org(tok).await?,
                role: Role::Owner,
                user: None,
            }
        };
        p.require(need)?;
        Ok(p)
    }

    async fn token_org(&self, tok: &str) -> ApiResult<String> {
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

    /// The signed-in person behind a session token (cached for a minute).
    pub async fn session(&self, tok: &str) -> ApiResult<Arc<Session>> {
        if let Some((s, at)) = self.sessions.read().await.get(tok)
            && at.elapsed() < CACHE_TTL
        {
            return Ok(s.clone());
        }
        let user = self
            .store()
            .session_user(tok)
            .await?
            .ok_or_else(|| ApiError::unauthorized("Your session has ended. Sign in again."))?;
        let orgs = self.store().memberships(user.user_id).await?;
        let s = Arc::new(Session { user, orgs });
        let mut cache = self.sessions.write().await;
        if cache.len() > 5000 {
            cache.retain(|_, (_, at)| at.elapsed() < CACHE_TTL);
        }
        cache.insert(tok.to_owned(), (s.clone(), Instant::now()));
        Ok(s)
    }

    /// Drop cached sessions after a membership, role or account change, so
    /// it takes effect on the next request rather than within a minute.
    pub async fn forget_sessions(&self) {
        self.sessions.write().await.clear();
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

pub fn bearer(h: &HeaderMap) -> Option<&str> {
    h.get("authorization")?
        .to_str()
        .ok()?
        .strip_prefix("Bearer ")
        .map(str::trim)
}
