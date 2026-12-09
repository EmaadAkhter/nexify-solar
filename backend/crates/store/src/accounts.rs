//! Users, org memberships, sign-in sessions and invitations.

use crate::*;
use anyhow::Result;
use chrono::{DateTime, Utc};
use sqlx::FromRow;
use uuid::Uuid;

/// Sessions last this long; signing in again makes a new one.
pub const SESSION_DAYS: i64 = 30;
/// Invitations last this long.
pub const INVITE_DAYS: i64 = 7;

#[derive(Debug, Clone, FromRow)]
pub struct UserRow {
    pub user_id: Uuid,
    pub email: String,
    pub name: String,
    pub pw_hash: String,
}

/// One org a user belongs to.
#[derive(Debug, Clone, FromRow)]
pub struct MembershipRow {
    pub org_id: String,
    pub org_name: Option<String>,
    pub role: String,
}

/// One member of an org.
#[derive(Debug, Clone, FromRow)]
pub struct MemberRow {
    pub user_id: Uuid,
    pub email: String,
    pub name: String,
    pub role: String,
    pub created_at: DateTime<Utc>,
}

#[derive(Debug, Clone, FromRow)]
pub struct InviteRow {
    pub code_hash: String,
    pub org_id: String,
    pub role: String,
    pub email: Option<String>,
    pub created_by: Option<String>,
    pub created_at: DateTime<Utc>,
    pub expires_at: DateTime<Utc>,
}

const INVITE_COLS: &str = "code_hash, org_id, role, email, created_by, created_at, expires_at";

impl Store {
    /// None if the email is taken.
    pub async fn create_user(
        &self,
        email: &str,
        name: &str,
        pw_hash: &str,
    ) -> Result<Option<Uuid>> {
        let id = Uuid::new_v4();
        let r = sqlx::query(
            "INSERT INTO users (user_id, email, name, pw_hash) VALUES ($1, $2, $3, $4) ON CONFLICT (email) DO NOTHING",
        )
        .bind(id)
        .bind(email)
        .bind(name)
        .bind(pw_hash)
        .execute(&self.db)
        .await?;
        Ok((r.rows_affected() == 1).then_some(id))
    }

    pub async fn user_by_email(&self, email: &str) -> Result<Option<UserRow>> {
        Ok(
            sqlx::query_as("SELECT user_id, email, name, pw_hash FROM users WHERE email = $1")
                .bind(email)
                .fetch_optional(&self.db)
                .await?,
        )
    }

    pub async fn user(&self, user_id: Uuid) -> Result<Option<UserRow>> {
        Ok(
            sqlx::query_as("SELECT user_id, email, name, pw_hash FROM users WHERE user_id = $1")
                .bind(user_id)
                .fetch_optional(&self.db)
                .await?,
        )
    }

    pub async fn set_user_name(&self, user_id: Uuid, name: &str) -> Result<()> {
        sqlx::query("UPDATE users SET name = $1 WHERE user_id = $2")
            .bind(name)
            .bind(user_id)
            .execute(&self.db)
            .await?;
        Ok(())
    }

    pub async fn set_password(&self, user_id: Uuid, pw_hash: &str) -> Result<()> {
        sqlx::query("UPDATE users SET pw_hash = $1 WHERE user_id = $2")
            .bind(pw_hash)
            .bind(user_id)
            .execute(&self.db)
            .await?;
        Ok(())
    }

    pub async fn org_name(&self, org_id: &str) -> Result<Option<String>> {
        let r: Option<(Option<String>,)> =
            sqlx::query_as("SELECT name FROM orgs WHERE org_id = $1")
                .bind(org_id)
                .fetch_optional(&self.db)
                .await?;
        Ok(r.and_then(|r| r.0))
    }

    pub async fn rename_org(&self, org_id: &str, name: &str) -> Result<()> {
        sqlx::query("UPDATE orgs SET name = $1 WHERE org_id = $2")
            .bind(name)
            .bind(org_id)
            .execute(&self.db)
            .await?;
        Ok(())
    }

    /// Add someone to an org, or change their role if they are in it already.
    pub async fn put_member(&self, org_id: &str, user_id: Uuid, role: &str) -> Result<()> {
        sqlx::query(
            "INSERT INTO memberships (org_id, user_id, role) VALUES ($1, $2, $3) \
             ON CONFLICT (org_id, user_id) DO UPDATE SET role = excluded.role",
        )
        .bind(org_id)
        .bind(user_id)
        .bind(role)
        .execute(&self.db)
        .await?;
        Ok(())
    }

    /// Add someone only if they are not a member yet (an invite never demotes).
    pub async fn add_member(&self, org_id: &str, user_id: Uuid, role: &str) -> Result<bool> {
        let r = sqlx::query(
            "INSERT INTO memberships (org_id, user_id, role) VALUES ($1, $2, $3) ON CONFLICT (org_id, user_id) DO NOTHING",
        )
        .bind(org_id)
        .bind(user_id)
        .bind(role)
        .execute(&self.db)
        .await?;
        Ok(r.rows_affected() == 1)
    }

    pub async fn remove_member(&self, org_id: &str, user_id: Uuid) -> Result<bool> {
        let r = sqlx::query("DELETE FROM memberships WHERE org_id = $1 AND user_id = $2")
            .bind(org_id)
            .bind(user_id)
            .execute(&self.db)
            .await?;
        Ok(r.rows_affected() == 1)
    }

    /// The orgs a user belongs to, oldest membership first.
    pub async fn memberships(&self, user_id: Uuid) -> Result<Vec<MembershipRow>> {
        Ok(sqlx::query_as(
            "SELECT m.org_id, o.name AS org_name, m.role FROM memberships m LEFT JOIN orgs o ON o.org_id = m.org_id \
             WHERE m.user_id = $1 ORDER BY m.created_at, m.org_id",
        )
        .bind(user_id)
        .fetch_all(&self.db)
        .await?)
    }

    pub async fn members(&self, org_id: &str) -> Result<Vec<MemberRow>> {
        Ok(sqlx::query_as(
            "SELECT u.user_id, u.email, u.name, m.role, m.created_at FROM memberships m JOIN users u ON u.user_id = m.user_id \
             WHERE m.org_id = $1 ORDER BY m.created_at, u.email",
        )
        .bind(org_id)
        .fetch_all(&self.db)
        .await?)
    }

    pub async fn count_owners(&self, org_id: &str) -> Result<i64> {
        let (n,): (i64,) =
            sqlx::query_as("SELECT count(*) FROM memberships WHERE org_id = $1 AND role = 'owner'")
                .bind(org_id)
                .fetch_one(&self.db)
                .await?;
        Ok(n)
    }

    // ---------- sessions ------------------------------------------------------

    pub async fn create_session(&self, token: &str, user_id: Uuid) -> Result<()> {
        sqlx::query("DELETE FROM sessions WHERE user_id = $1 AND expires_at < now()")
            .bind(user_id)
            .execute(&self.db)
            .await?;
        sqlx::query(
            "INSERT INTO sessions (token_hash, user_id, expires_at) VALUES ($1, $2, now() + $3::INTERVAL)",
        )
        .bind(domain::auth::sha256_hex(token))
        .bind(user_id)
        .bind(format!("{SESSION_DAYS} days"))
        .execute(&self.db)
        .await?;
        Ok(())
    }

    /// The user a live session belongs to.
    pub async fn session_user(&self, token: &str) -> Result<Option<UserRow>> {
        Ok(sqlx::query_as(
            "SELECT u.user_id, u.email, u.name, u.pw_hash FROM sessions s JOIN users u ON u.user_id = s.user_id \
             WHERE s.token_hash = $1 AND s.expires_at > now()",
        )
        .bind(domain::auth::sha256_hex(token))
        .fetch_optional(&self.db)
        .await?)
    }

    pub async fn delete_session(&self, token: &str) -> Result<()> {
        sqlx::query("DELETE FROM sessions WHERE token_hash = $1")
            .bind(domain::auth::sha256_hex(token))
            .execute(&self.db)
            .await?;
        Ok(())
    }

    /// Sign a user out everywhere except, optionally, one session.
    pub async fn delete_other_sessions(&self, user_id: Uuid, keep: Option<&str>) -> Result<()> {
        sqlx::query("DELETE FROM sessions WHERE user_id = $1 AND token_hash <> $2")
            .bind(user_id)
            .bind(keep.map(domain::auth::sha256_hex).unwrap_or_default())
            .execute(&self.db)
            .await?;
        Ok(())
    }

    // ---------- invites -------------------------------------------------------

    pub async fn create_invite(
        &self,
        code: &str,
        org_id: &str,
        role: &str,
        email: Option<&str>,
        created_by: &str,
    ) -> Result<()> {
        sqlx::query("DELETE FROM invites WHERE expires_at < now()")
            .execute(&self.db)
            .await?;
        sqlx::query(
            "INSERT INTO invites (code_hash, org_id, role, email, created_by, expires_at) \
             VALUES ($1, $2, $3, $4, $5, now() + $6::INTERVAL)",
        )
        .bind(domain::auth::sha256_hex(code))
        .bind(org_id)
        .bind(role)
        .bind(email)
        .bind(created_by)
        .bind(format!("{INVITE_DAYS} days"))
        .execute(&self.db)
        .await?;
        Ok(())
    }

    /// A live invite, by the code from its link.
    pub async fn invite(&self, code: &str) -> Result<Option<InviteRow>> {
        Ok(sqlx::query_as(&format!(
            "SELECT {INVITE_COLS} FROM invites WHERE code_hash = $1 AND expires_at > now()"
        ))
        .bind(domain::auth::sha256_hex(code))
        .fetch_optional(&self.db)
        .await?)
    }

    pub async fn invites(&self, org_id: &str) -> Result<Vec<InviteRow>> {
        Ok(sqlx::query_as(&format!(
            "SELECT {INVITE_COLS} FROM invites WHERE org_id = $1 AND expires_at > now() ORDER BY created_at DESC"
        ))
        .bind(org_id)
        .fetch_all(&self.db)
        .await?)
    }

    /// Revoke by the stored hash (the console never sees the code again).
    pub async fn delete_invite(&self, org_id: &str, code_hash: &str) -> Result<bool> {
        let r = sqlx::query("DELETE FROM invites WHERE org_id = $1 AND code_hash = $2")
            .bind(org_id)
            .bind(code_hash)
            .execute(&self.db)
            .await?;
        Ok(r.rows_affected() == 1)
    }
}
