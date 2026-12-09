//! People: sign-up, sign-in, the signed-in person's orgs, members, roles and
//! invitations. Sessions are bearer tokens (`nxs_…`); the website keeps the
//! token in an httpOnly cookie and sends it on the person's behalf.
//!
//! Roles (each includes the ones below it):
//!   viewer   sees sites, devices, cases
//!   operator sends clean/stop, acknowledges cases, writes notes
//!   admin    adds and removes devices, edits sites, invites people
//!   owner    manages admins and owners, renames the org

use crate::error::{ApiError, ApiResult};
use crate::state::{AppState, Principal, Session, bearer};
use axum::Json;
use axum::extract::{Path, State};
use axum::http::{HeaderMap, StatusCode};
use domain::account::{self, Role};
use serde::Deserialize;
use serde_json::{Value, json};
use std::time::{Duration, Instant};
use uuid::Uuid;

/// Five wrong passwords for one email in 15 minutes locks it for the rest of the window.
const MAX_FAILURES: u32 = 5;
const FAILURE_WINDOW: Duration = Duration::from_secs(15 * 60);

fn name_ok(s: &str, what: &str, max: usize) -> ApiResult<String> {
    let t = s.trim();
    if t.is_empty() || t.chars().count() > max {
        return Err(ApiError::bad(format!("{what} must be 1–{max} characters.")));
    }
    Ok(t.to_owned())
}

fn password_ok(pw: &str) -> ApiResult<()> {
    let n = pw.chars().count();
    if n < account::MIN_PASSWORD {
        return Err(ApiError::bad(format!(
            "Use a password of at least {} characters.",
            account::MIN_PASSWORD
        )));
    }
    if n > account::MAX_PASSWORD {
        return Err(ApiError::bad("That password is too long."));
    }
    Ok(())
}

async fn hash(pw: String) -> ApiResult<String> {
    tokio::task::spawn_blocking(move || account::hash_password(&pw))
        .await
        .map_err(|e| anyhow::anyhow!("hashing: {e}").into())
}

async fn verify(hash: String, pw: String) -> bool {
    tokio::task::spawn_blocking(move || account::verify_password(&hash, &pw))
        .await
        .unwrap_or(false)
}

fn user_json(u: &store::UserRow) -> Value {
    json!({ "id": u.user_id, "email": u.email, "name": u.name })
}

fn orgs_json(orgs: &[store::MembershipRow]) -> Value {
    orgs.iter()
        .map(|m| json!({ "id": m.org_id, "name": m.org_name.clone().unwrap_or_else(|| m.org_id.clone()), "role": m.role }))
        .collect()
}

async fn new_session(app: &AppState, user: &store::UserRow) -> ApiResult<Json<Value>> {
    let token = account::new_session_token();
    app.store().create_session(&token, user.user_id).await?;
    let orgs = app.store().memberships(user.user_id).await?;
    Ok(Json(json!({
        "token": token, "user": user_json(user), "orgs": orgs_json(&orgs),
        "expiresInDays": store::SESSION_DAYS,
    })))
}

async fn session_of(app: &AppState, h: &HeaderMap) -> ApiResult<(String, std::sync::Arc<Session>)> {
    let tok = bearer(h)
        .filter(|t| t.starts_with(account::SESSION_PREFIX))
        .ok_or_else(|| ApiError::unauthorized("Sign in first."))?;
    let s = app.session(tok).await?;
    Ok((tok.to_owned(), s))
}

/// Create a fresh org with this user as its owner.
async fn found_org(app: &AppState, user: Uuid, name: &str) -> ApiResult<String> {
    let id = account::org_id_for(name);
    app.store().ensure_org(&id, name).await?;
    app.store()
        .put_member(&id, user, Role::Owner.as_str())
        .await?;
    Ok(id)
}

/// Join through an invite. Never lowers the role of someone already in the org.
async fn redeem(app: &AppState, code: &str, user: Uuid) -> ApiResult<String> {
    let inv = live_invite(app, code).await?;
    app.store().add_member(&inv.org_id, user, &inv.role).await?;
    app.store()
        .delete_invite(&inv.org_id, &inv.code_hash)
        .await?;
    Ok(inv.org_id)
}

async fn live_invite(app: &AppState, code: &str) -> ApiResult<store::InviteRow> {
    let code = code.trim().to_lowercase();
    if !account::valid_invite_code(&code) {
        return Err(ApiError::not_found("That invitation link is not valid."));
    }
    app.store()
        .invite(&code)
        .await?
        .ok_or_else(|| ApiError::not_found("That invitation has expired or was already used."))
}

// ---------- sign-up, sign-in, sign-out -------------------------------------------

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct SignupReq {
    email: String,
    password: String,
    name: String,
    /// A new org to create and own. Ignored when `invite` is given.
    #[serde(default)]
    org_name: Option<String>,
    #[serde(default)]
    invite: Option<String>,
}

pub async fn signup(
    State(app): State<AppState>,
    Json(r): Json<SignupReq>,
) -> ApiResult<(StatusCode, Json<Value>)> {
    let email = account::normalise_email(&r.email)
        .ok_or_else(|| ApiError::bad("Enter a valid email address."))?;
    let name = name_ok(&r.name, "Your name", 60)?;
    password_ok(&r.password)?;
    let invite = r.invite.as_deref().map(str::trim).filter(|s| !s.is_empty());
    // Check the invite (or the org name) before creating anything.
    let org_name = match invite {
        Some(code) => {
            live_invite(&app, code).await?;
            None
        }
        None => Some(name_ok(
            r.org_name.as_deref().unwrap_or(""),
            "Organisation name",
            80,
        )?),
    };
    let pw_hash = hash(r.password).await?;
    let id = app
        .store()
        .create_user(&email, &name, &pw_hash)
        .await?
        .ok_or_else(|| {
            ApiError::new(
                StatusCode::CONFLICT,
                "An account with this email already exists. Sign in instead.",
            )
        })?;
    match (invite, org_name) {
        (Some(code), _) => {
            redeem(&app, code, id).await?;
        }
        (None, Some(n)) => {
            found_org(&app, id, &n).await?;
        }
        _ => {}
    }
    let user = app
        .store()
        .user(id)
        .await?
        .ok_or_else(|| anyhow::anyhow!("user vanished"))?;
    tracing::info!(user = %id, "account created");
    Ok((StatusCode::CREATED, new_session(&app, &user).await?))
}

#[derive(Deserialize)]
pub struct LoginReq {
    email: String,
    password: String,
}

pub async fn login(State(app): State<AppState>, Json(r): Json<LoginReq>) -> ApiResult<Json<Value>> {
    let email = account::normalise_email(&r.email).unwrap_or_default();
    {
        let mut f = app.failures.lock().expect("failures lock");
        f.retain(|_, (_, at)| at.elapsed() < FAILURE_WINDOW);
        if f.get(&email).is_some_and(|(n, _)| *n >= MAX_FAILURES) {
            return Err(ApiError::new(
                StatusCode::TOO_MANY_REQUESTS,
                "Too many wrong passwords for this email. Try again in 15 minutes.",
            ));
        }
    }
    let user = if email.is_empty() {
        None
    } else {
        app.store().user_by_email(&email).await?
    };
    let hash = user
        .as_ref()
        .map_or_else(|| account::dummy_hash().to_owned(), |u| u.pw_hash.clone());
    let ok = verify(hash, r.password).await && user.is_some();
    let Some(user) = user.filter(|_| ok) else {
        if !email.is_empty() {
            let mut f = app.failures.lock().expect("failures lock");
            let e = f.entry(email).or_insert((0, Instant::now()));
            e.0 += 1;
        }
        return Err(ApiError::unauthorized(
            "That email and password do not match.",
        ));
    };
    app.failures.lock().expect("failures lock").remove(&email);
    new_session(&app, &user).await
}

pub async fn logout(State(app): State<AppState>, h: HeaderMap) -> ApiResult<Json<Value>> {
    if let Some(tok) = bearer(&h).filter(|t| t.starts_with(account::SESSION_PREFIX)) {
        app.store().delete_session(tok).await?;
        app.forget_sessions().await;
    }
    Ok(Json(json!({ "ok": true })))
}

// ---------- the signed-in person --------------------------------------------------

pub async fn me(State(app): State<AppState>, h: HeaderMap) -> ApiResult<Json<Value>> {
    let (_, s) = session_of(&app, &h).await?;
    Ok(Json(
        json!({ "user": user_json(&s.user), "orgs": orgs_json(&s.orgs) }),
    ))
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
pub struct MeEdit {
    name: Option<String>,
    password: Option<String>,
    current_password: Option<String>,
}

pub async fn patch_me(
    State(app): State<AppState>,
    h: HeaderMap,
    Json(e): Json<MeEdit>,
) -> ApiResult<Json<Value>> {
    let (tok, s) = session_of(&app, &h).await?;
    if let Some(n) = &e.name {
        app.store()
            .set_user_name(s.user.user_id, &name_ok(n, "Your name", 60)?)
            .await?;
    }
    if let Some(pw) = e.password {
        if app
            .demo_email
            .as_deref()
            .is_some_and(|d| *d == s.user.email)
        {
            return Err(ApiError::new(
                StatusCode::FORBIDDEN,
                "The demo account is shared, so its password can't be changed.",
            ));
        }
        password_ok(&pw)?;
        if !verify(
            s.user.pw_hash.clone(),
            e.current_password.unwrap_or_default(),
        )
        .await
        {
            return Err(ApiError::bad("Your current password is not right."));
        }
        app.store()
            .set_password(s.user.user_id, &hash(pw).await?)
            .await?;
        // A new password signs out every other browser.
        app.store()
            .delete_other_sessions(s.user.user_id, Some(&tok))
            .await?;
    }
    app.forget_sessions().await;
    Ok(Json(json!({ "ok": true })))
}

#[derive(Deserialize)]
pub struct NewOrg {
    name: String,
}

/// A signed-in person starts another org (they own it).
pub async fn create_org(
    State(app): State<AppState>,
    h: HeaderMap,
    Json(r): Json<NewOrg>,
) -> ApiResult<Json<Value>> {
    let (_, s) = session_of(&app, &h).await?;
    if s.orgs.iter().filter(|m| m.role == "owner").count() >= 10 {
        return Err(ApiError::bad("You already own 10 organisations."));
    }
    let id = found_org(
        &app,
        s.user.user_id,
        &name_ok(&r.name, "Organisation name", 80)?,
    )
    .await?;
    app.forget_sessions().await;
    Ok(Json(json!({ "ok": true, "id": id })))
}

// ---------- invitations -----------------------------------------------------------

/// Anyone with the link: which org and role it is for (shown before accepting).
pub async fn peek_invite(
    State(app): State<AppState>,
    Path(code): Path<String>,
) -> ApiResult<Json<Value>> {
    let inv = live_invite(&app, &code).await?;
    let org = app
        .store()
        .org_name(&inv.org_id)
        .await?
        .unwrap_or(inv.org_id.clone());
    Ok(Json(json!({
        "org": org, "orgId": inv.org_id, "role": inv.role, "email": inv.email,
        "invitedBy": inv.created_by, "expiresAt": inv.expires_at.timestamp_millis(),
    })))
}

pub async fn accept_invite(
    State(app): State<AppState>,
    h: HeaderMap,
    Path(code): Path<String>,
) -> ApiResult<Json<Value>> {
    let (_, s) = session_of(&app, &h).await?;
    let org = redeem(&app, &code, s.user.user_id).await?;
    app.forget_sessions().await;
    Ok(Json(json!({ "ok": true, "orgId": org })))
}

#[derive(Deserialize)]
pub struct InviteReq {
    role: String,
    #[serde(default)]
    email: Option<String>,
}

pub async fn create_invite(
    State(app): State<AppState>,
    h: HeaderMap,
    Json(r): Json<InviteReq>,
) -> ApiResult<Json<Value>> {
    let p = app.auth_org(&h, Role::Admin).await?;
    let role = Role::parse(&r.role)
        .ok_or_else(|| ApiError::bad("Role must be owner, admin, operator or viewer."))?;
    if role > p.role {
        return Err(ApiError::new(
            StatusCode::FORBIDDEN,
            "You cannot invite someone with a higher role than yours.",
        ));
    }
    let email = match r.email.as_deref().map(str::trim).filter(|s| !s.is_empty()) {
        Some(e) => Some(
            account::normalise_email(e)
                .ok_or_else(|| ApiError::bad("Enter a valid email address, or leave it empty."))?,
        ),
        None => None,
    };
    let code = account::new_invite_code();
    app.store()
        .create_invite(&code, &p.org, role.as_str(), email.as_deref(), &p.who(None))
        .await?;
    Ok(Json(json!({
        "code": code, "role": role.as_str(), "url": format!("{}/console/invite/{code}", app.console_url),
        "expiresInDays": store::INVITE_DAYS,
    })))
}

pub async fn delete_invite(
    State(app): State<AppState>,
    h: HeaderMap,
    Path(id): Path<String>,
) -> ApiResult<Json<Value>> {
    let p = app.auth_org(&h, Role::Admin).await?;
    if !app.store().delete_invite(&p.org, &id).await? {
        return Err(ApiError::not_found("Invitation not found."));
    }
    Ok(Json(json!({ "ok": true })))
}

// ---------- the current org: members and roles --------------------------------

/// The org, its members and (for admins) open invitations.
pub async fn org(State(app): State<AppState>, h: HeaderMap) -> ApiResult<Json<Value>> {
    let p = app.auth_org(&h, Role::Viewer).await?;
    let name = app.store().org_name(&p.org).await?.unwrap_or(p.org.clone());
    let members: Vec<Value> = app
        .store()
        .members(&p.org)
        .await?
        .iter()
        .map(|m| json!({ "id": m.user_id, "email": m.email, "name": m.name, "role": m.role, "since": m.created_at.timestamp_millis() }))
        .collect();
    let invites: Vec<Value> = if p.role >= Role::Admin {
        app.store()
            .invites(&p.org)
            .await?
            .iter()
            .map(|i| json!({ "id": i.code_hash, "role": i.role, "email": i.email, "by": i.created_by,
                "createdAt": i.created_at.timestamp_millis(), "expiresAt": i.expires_at.timestamp_millis() }))
            .collect()
    } else {
        vec![]
    };
    Ok(Json(json!({
        "id": p.org, "name": name, "role": p.role.as_str(),
        "me": p.user.as_ref().map(|u| u.user_id),
        "members": members, "invites": invites,
    })))
}

#[derive(Deserialize)]
pub struct OrgEdit {
    name: String,
}

pub async fn patch_org(
    State(app): State<AppState>,
    h: HeaderMap,
    Json(e): Json<OrgEdit>,
) -> ApiResult<Json<Value>> {
    let p = app.auth_org(&h, Role::Owner).await?;
    app.store()
        .rename_org(&p.org, &name_ok(&e.name, "Organisation name", 80)?)
        .await?;
    app.forget_sessions().await;
    Ok(Json(json!({ "ok": true })))
}

fn member_id(s: &str) -> ApiResult<Uuid> {
    Uuid::parse_str(s).map_err(|_| ApiError::not_found("Member not found."))
}

/// The member's current role, checking the caller may manage them: admins
/// manage operators and viewers, owners manage everyone.
async fn managed_role(app: &AppState, p: &Principal, user: Uuid) -> ApiResult<Role> {
    let m = app
        .store()
        .members(&p.org)
        .await?
        .into_iter()
        .find(|m| m.user_id == user)
        .ok_or_else(|| ApiError::not_found("Member not found."))?;
    let role = Role::parse(&m.role).unwrap_or(Role::Viewer);
    if role >= Role::Admin && p.role < Role::Owner {
        return Err(ApiError::new(
            StatusCode::FORBIDDEN,
            "Only an owner can change an admin or owner.",
        ));
    }
    Ok(role)
}

async fn keep_an_owner(app: &AppState, org: &str, was: Role) -> ApiResult<()> {
    if was == Role::Owner && app.store().count_owners(org).await? <= 1 {
        return Err(ApiError::new(
            StatusCode::CONFLICT,
            "An organisation needs at least one owner. Make someone else an owner first.",
        ));
    }
    Ok(())
}

#[derive(Deserialize)]
pub struct RoleEdit {
    role: String,
}

pub async fn patch_member(
    State(app): State<AppState>,
    h: HeaderMap,
    Path(id): Path<String>,
    Json(e): Json<RoleEdit>,
) -> ApiResult<Json<Value>> {
    let p = app.auth_org(&h, Role::Admin).await?;
    let user = member_id(&id)?;
    let new = Role::parse(&e.role)
        .ok_or_else(|| ApiError::bad("Role must be owner, admin, operator or viewer."))?;
    let was = managed_role(&app, &p, user).await?;
    if new >= Role::Admin && p.role < Role::Owner {
        return Err(ApiError::new(
            StatusCode::FORBIDDEN,
            "Only an owner can make someone an admin or owner.",
        ));
    }
    if new != Role::Owner {
        keep_an_owner(&app, &p.org, was).await?;
    }
    app.store().put_member(&p.org, user, new.as_str()).await?;
    app.forget_sessions().await;
    Ok(Json(json!({ "ok": true, "role": new.as_str() })))
}

/// Remove a member, or leave the org yourself (any role may leave).
pub async fn delete_member(
    State(app): State<AppState>,
    h: HeaderMap,
    Path(id): Path<String>,
) -> ApiResult<Json<Value>> {
    let p = app.auth_org(&h, Role::Viewer).await?;
    let user = member_id(&id)?;
    let me = p.user.as_ref().map(|u| u.user_id) == Some(user);
    let was = if me {
        p.role
    } else {
        p.require(Role::Admin)?;
        managed_role(&app, &p, user).await?
    };
    keep_an_owner(&app, &p.org, was).await?;
    if !app.store().remove_member(&p.org, user).await? {
        return Err(ApiError::not_found("Member not found."));
    }
    app.forget_sessions().await;
    Ok(Json(json!({ "ok": true })))
}
