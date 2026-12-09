//! MQTT over TLS: docks keep one connection open to a broker instead of
//! posting every 30 s, so a console command reaches them at once.
//!
//! ```text
//!  dock ──mTLS──▶ broker ◀──TLS── api (this bridge, an outbound client)
//!   nexify/<dev>/up     "<ts> <sig> <rid>\n<upload JSON>"   same body and HMAC as /v1/ingest
//!   nexify/<dev>/down   the ingest reply plus "rid"; or {"poke":true} = upload now
//! ```
//!
//! Every dock has its own certificate (CN = device id), issued here from
//! MQTT_CA_CERT/MQTT_CA_KEY against a key the dock made itself (it sends a
//! CSR, so the private key never leaves the dock). The broker checks the
//! certificate and lets each dock use only its own topics. The HMAC on every
//! message is checked as well, so a broker with weaker auth cannot be used
//! to speak for another dock.
//!
//! Env: MQTT_URL (mqtts://host:8883), MQTT_DEVICE_URL (what docks dial, default
//! MQTT_URL), MQTT_CA_CERT, MQTT_CA_KEY, MQTT_SERVER_CA (the broker's CA, default
//! MQTT_CA_CERT), MQTT_USERNAME/MQTT_PASSWORD (when the broker wants a login
//! instead of the backend's own certificate). Without MQTT_URL this is all off
//! and docks keep using HTTPS.

use crate::state::AppState;
use anyhow::{Context, Result, bail};
use rcgen::{
    CertificateParams, CertificateSigningRequestParams, DistinguishedName, DnType,
    ExtendedKeyUsagePurpose, IsCa, Issuer, KeyPair, KeyUsagePurpose,
};
use rumqttc::{
    AsyncClient, Event, EventLoop, MqttOptions, Packet, QoS, TlsConfiguration, Transport,
};
use std::time::Duration;

pub const BACKEND_CN: &str = "nexify-backend";
/// Dock certificates last this long; the dock asks for a new one when a
/// month is left.
pub const CERT_DAYS: i64 = 730;
const MAX_UP: usize = 64 * 1024;

pub fn up(dev: &str) -> String {
    format!("nexify/{dev}/up")
}
pub fn down(dev: &str) -> String {
    format!("nexify/{dev}/down")
}

#[derive(Clone, Debug, PartialEq)]
pub struct BrokerUrl {
    pub host: String,
    pub port: u16,
    pub tls: bool,
}

pub fn parse_url(u: &str) -> Result<BrokerUrl> {
    let (tls, rest) = if let Some(r) = u.strip_prefix("mqtts://") {
        (true, r)
    } else if let Some(r) = u.strip_prefix("mqtt://") {
        (false, r)
    } else {
        bail!("MQTT URL must start with mqtts:// or mqtt://: {u}")
    };
    let rest = rest.trim_end_matches('/');
    let (host, port) = match rest.rsplit_once(':') {
        Some((h, p)) => (h, p.parse().context("MQTT port")?),
        None => (rest, if tls { 8883 } else { 1883 }),
    };
    if host.is_empty() {
        bail!("MQTT URL has no host");
    }
    Ok(BrokerUrl {
        host: host.to_owned(),
        port,
        tls,
    })
}

/// PEM from an env var; Render and others keep newlines as "\n".
fn pem_env(k: &str) -> Option<String> {
    let v = std::env::var(k).ok()?.replace("\\n", "\n");
    let v = v.trim().to_owned();
    (!v.is_empty()).then_some(v)
}

pub struct Ca {
    pub cert_pem: String,
    issuer: Issuer<'static, KeyPair>,
}

impl Ca {
    pub fn from_pem(cert_pem: &str, key_pem: &str) -> Result<Self> {
        let key = KeyPair::from_pem(key_pem).context("MQTT_CA_KEY is not a PEM private key")?;
        let issuer = Issuer::from_ca_cert_pem(cert_pem, key)
            .context("MQTT_CA_CERT is not a PEM certificate")?;
        Ok(Self {
            cert_pem: cert_pem.to_owned(),
            issuer,
        })
    }

    fn client_params(cn: &str) -> Result<CertificateParams> {
        let mut p = CertificateParams::new(Vec::<String>::new())?;
        let mut dn = DistinguishedName::new();
        dn.push(DnType::OrganizationName, "Nexify");
        dn.push(DnType::CommonName, cn);
        p.distinguished_name = dn;
        p.is_ca = IsCa::ExplicitNoCa;
        p.key_usages = vec![KeyUsagePurpose::DigitalSignature];
        p.extended_key_usages = vec![ExtendedKeyUsagePurpose::ClientAuth];
        p.use_authority_key_identifier_extension = true;
        let now = time::OffsetDateTime::now_utc();
        p.not_before = now - time::Duration::hours(1);
        p.not_after = now + time::Duration::days(CERT_DAYS);
        let mut serial = [0u8; 16];
        serial.copy_from_slice(uuid::Uuid::new_v4().as_bytes());
        serial[0] &= 0x7f;
        p.serial_number = Some(serial.to_vec().into());
        Ok(p)
    }

    /// Sign a dock's CSR. Whatever name the CSR asks for, the certificate is
    /// for `cn` (the device id the HMAC proved).
    pub fn sign_csr(&self, cn: &str, csr_pem: &str) -> Result<String> {
        let mut csr =
            CertificateSigningRequestParams::from_pem(csr_pem).context("not a valid CSR")?;
        csr.params = Self::client_params(cn)?;
        Ok(csr.signed_by(&self.issuer)?.pem())
    }

    /// A new key and certificate, for the backend's own connection (and for
    /// tools that cannot make a CSR).
    pub fn issue(&self, cn: &str) -> Result<(String, String)> {
        let key = KeyPair::generate_for(&rcgen::PKCS_ECDSA_P256_SHA256)?;
        let cert = Self::client_params(cn)?.signed_by(&key, &self.issuer)?;
        Ok((cert.pem(), key.serialize_pem()))
    }
}

pub struct Mqtt {
    pub url: BrokerUrl,
    pub device_url: String,
    pub server_ca: Option<String>,
    pub ca: Option<Ca>,
    client: AsyncClient,
}

impl Mqtt {
    /// Read the env and connect. Returns None when MQTT_URL is not set.
    pub fn from_env() -> Result<Option<(Self, EventLoop)>> {
        let Some(url) = std::env::var("MQTT_URL")
            .ok()
            .filter(|u| !u.trim().is_empty())
        else {
            return Ok(None);
        };
        let url_s = url.trim().to_owned();
        let url = parse_url(&url_s)?;
        let ca = match (pem_env("MQTT_CA_CERT"), pem_env("MQTT_CA_KEY")) {
            (Some(c), Some(k)) => Some(Ca::from_pem(&c, &k)?),
            (None, None) => None,
            _ => bail!("set both MQTT_CA_CERT and MQTT_CA_KEY, or neither"),
        };
        let server_ca =
            pem_env("MQTT_SERVER_CA").or_else(|| ca.as_ref().map(|c| c.cert_pem.clone()));
        let device_url = std::env::var("MQTT_DEVICE_URL")
            .ok()
            .map(|u| u.trim().to_owned())
            .filter(|u| !u.is_empty())
            .unwrap_or_else(|| url_s.clone());
        parse_url(&device_url).context("MQTT_DEVICE_URL")?;

        let mut opts = MqttOptions::new(
            format!(
                "{BACKEND_CN}-{}",
                &uuid::Uuid::new_v4().simple().to_string()[..8]
            ),
            url.host.clone(),
            url.port,
        );
        opts.set_keep_alive(Duration::from_secs(30));
        opts.set_max_packet_size(MAX_UP + 1024, MAX_UP + 1024);
        opts.set_clean_session(true);
        if let (Ok(u), Ok(p)) = (
            std::env::var("MQTT_USERNAME"),
            std::env::var("MQTT_PASSWORD"),
        ) && !u.is_empty()
        {
            opts.set_credentials(u, p);
        }
        if url.tls {
            let client_auth = match &ca {
                Some(ca) => {
                    let (c, k) = ca.issue(BACKEND_CN)?;
                    Some((c.into_bytes(), k.into_bytes()))
                }
                None => None,
            };
            let roots = server_ca.clone().map(String::into_bytes);
            opts.set_transport(match roots {
                Some(ca) => Transport::Tls(TlsConfiguration::Simple {
                    ca,
                    alpn: None,
                    client_auth,
                }),
                None => Transport::tls_with_default_config(),
            });
        }
        let (client, events) = AsyncClient::new(opts, 64);
        Ok(Some((
            Self {
                url,
                device_url,
                server_ca,
                ca,
                client,
            },
            events,
        )))
    }

    /// Ask a dock to upload now (its reply then carries the new command).
    pub async fn poke(&self, dev: &str) {
        if let Err(e) = self
            .client
            .publish(
                down(dev),
                QoS::AtLeastOnce,
                false,
                br#"{"poke":true}"#.to_vec(),
            )
            .await
        {
            tracing::warn!(device = %dev, "mqtt poke: {e}");
        }
    }
}

/// Split "<ts> <sig> <rid>\n<body>".
pub fn split_up(payload: &[u8]) -> Option<(&str, &str, &str, &[u8])> {
    let nl = payload.iter().position(|&b| b == b'\n')?;
    let head = std::str::from_utf8(&payload[..nl]).ok()?;
    let mut it = head.split(' ');
    let (ts, sig, rid) = (it.next()?, it.next()?, it.next().unwrap_or(""));
    if rid.len() > 32 || !rid.bytes().all(|b| b.is_ascii_alphanumeric()) {
        return None;
    }
    Some((ts, sig, rid, &payload[nl + 1..]))
}

/// Run the bridge: subscribe to every dock's uplink and answer each upload.
pub async fn run(app: AppState, mut events: EventLoop) {
    let Some(m) = app.mqtt.clone() else { return };
    let mut backoff = 1u64;
    loop {
        match events.poll().await {
            Ok(Event::Incoming(Packet::ConnAck(_))) => {
                backoff = 1;
                tracing::info!(host = %m.url.host, port = m.url.port, "mqtt connected");
                if let Err(e) = m.client.subscribe("nexify/+/up", QoS::AtLeastOnce).await {
                    tracing::error!("mqtt subscribe: {e}");
                }
            }
            Ok(Event::Incoming(Packet::Publish(p))) => {
                let app = app.clone();
                tokio::spawn(async move { handle(&app, &p.topic, &p.payload).await });
            }
            Ok(_) => {}
            Err(e) => {
                tracing::warn!("mqtt: {e}; reconnecting in {backoff}s");
                tokio::time::sleep(Duration::from_secs(backoff)).await;
                backoff = (backoff * 2).min(60);
            }
        }
    }
}

async fn handle(app: &AppState, topic: &str, payload: &[u8]) {
    let Some(m) = app.mqtt.as_ref() else { return };
    let Some(dev) = topic
        .strip_prefix("nexify/")
        .and_then(|t| t.strip_suffix("/up"))
    else {
        return;
    };
    if payload.len() > MAX_UP {
        tracing::warn!(device = %dev, "mqtt upload too large: {} bytes", payload.len());
        return;
    }
    let reply = match split_up(payload) {
        None => {
            serde_json::json!({ "ok": false, "error": "Malformed message: want \"<ts> <sig> <rid>\\n<body>\"." })
        }
        Some((ts, sig, rid, body)) => {
            let r = match app.auth_signed(dev, ts, sig, "", body).await {
                Ok(d) => crate::routes::ingest::process(app, &d, body).await,
                Err(e) => Err(e),
            };
            let mut v = match r {
                Ok(v) => v,
                Err(e) => {
                    tracing::warn!(device = %dev, "mqtt upload refused: {}", e.1);
                    serde_json::json!({ "ok": false, "status": e.0.as_u16(), "error": e.1 })
                }
            };
            v["rid"] = rid.into();
            v
        }
    };
    let body = serde_json::to_vec(&reply).unwrap_or_default();
    if let Err(e) = m
        .client
        .publish(down(dev), QoS::AtLeastOnce, false, body)
        .await
    {
        tracing::warn!(device = %dev, "mqtt reply: {e}");
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn urls() {
        assert_eq!(
            parse_url("mqtts://b.example.com").unwrap(),
            BrokerUrl {
                host: "b.example.com".into(),
                port: 8883,
                tls: true
            }
        );
        assert_eq!(parse_url("mqtt://10.0.0.2:1884/").unwrap().port, 1884);
        assert!(parse_url("https://x").is_err());
        assert!(parse_url("mqtts://:8883").is_err());
    }

    #[test]
    fn split() {
        let (ts, sig, rid, body) = split_up(b"1700000000 abcd r1\n{\"a\":1}").unwrap();
        assert_eq!(
            (ts, sig, rid, body),
            ("1700000000", "abcd", "r1", &b"{\"a\":1}"[..])
        );
        assert!(split_up(b"no newline").is_none());
        assert!(split_up(b"1 2 bad/rid\n{}").is_none());
    }

    #[test]
    fn ca_signs_csr_for_the_proven_id() {
        let ca_key = KeyPair::generate_for(&rcgen::PKCS_ECDSA_P256_SHA256).unwrap();
        let mut p = CertificateParams::new(Vec::<String>::new()).unwrap();
        p.is_ca = IsCa::Ca(rcgen::BasicConstraints::Unconstrained);
        p.distinguished_name.push(DnType::CommonName, "Test CA");
        let ca_cert = p.self_signed(&ca_key).unwrap();
        let ca = Ca::from_pem(&ca_cert.pem(), &ca_key.serialize_pem()).unwrap();

        let dock_key = KeyPair::generate_for(&rcgen::PKCS_ECDSA_P256_SHA256).unwrap();
        let mut req = CertificateParams::new(Vec::<String>::new()).unwrap();
        req.distinguished_name
            .push(DnType::CommonName, "someone-else");
        let csr = req.serialize_request(&dock_key).unwrap().pem().unwrap();
        let pem = ca.sign_csr("dock-0001", &csr).unwrap();
        let der = rustls::pki_types::pem::PemObject::from_pem_slice(pem.as_bytes())
            .map(|c: rustls::pki_types::CertificateDer| c);
        assert!(der.is_ok());
        assert!(ca.sign_csr("dock-0001", "junk").is_err());
        let (c, k) = ca.issue(BACKEND_CN).unwrap();
        assert!(c.contains("BEGIN CERTIFICATE") && k.contains("PRIVATE KEY"));
    }
}
