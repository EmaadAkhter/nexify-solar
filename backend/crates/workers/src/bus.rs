//! NATS JetStream: streams, publishing with de-duplication, consumers.

use anyhow::{Context, Result};
use async_nats::jetstream::{self, consumer::pull, stream};
use serde::Serialize;
use std::time::Duration;

#[derive(Clone)]
pub struct Bus {
    pub client: async_nats::Client,
    pub js: jetstream::Context,
}

impl Bus {
    pub async fn connect(url: &str) -> Result<Self> {
        let mut last = None;
        for attempt in 0..30 {
            match async_nats::connect(url).await {
                Ok(client) => {
                    let js = jetstream::new(client.clone());
                    let bus = Self { client, js };
                    bus.ensure_streams().await?;
                    return Ok(bus);
                }
                Err(e) => {
                    tracing::warn!(attempt, "nats not ready: {e}");
                    last = Some(e);
                    tokio::time::sleep(Duration::from_secs(1)).await;
                }
            }
        }
        Err(last.expect("set")).context("connecting to NATS")
    }

    async fn ensure_streams(&self) -> Result<()> {
        use domain::subjects::*;
        for (name, subject) in [
            (STREAM_TELEMETRY, TELEMETRY_ALL),
            (STREAM_SERVER, SERVER_ALL),
        ] {
            self.js
                .get_or_create_stream(stream::Config {
                    name: name.to_owned(),
                    subjects: vec![subject.to_owned()],
                    storage: stream::StorageType::File,
                    // Seven days to replay if Cassandra is down for a while.
                    max_age: Duration::from_secs(7 * 86400),
                    // Docks re-send a batch when the HTTP reply is lost; JetStream
                    // drops the copy if it arrives within this window.
                    duplicate_window: Duration::from_secs(3600),
                    ..Default::default()
                })
                .await
                .with_context(|| format!("creating stream {name}"))?;
        }
        Ok(())
    }

    /// Publish JSON to JetStream and wait for the stream to store it.
    /// `msg_id` de-duplicates retries.
    pub async fn publish<T: Serialize>(
        &self,
        subject: String,
        msg_id: Option<&str>,
        value: &T,
    ) -> Result<()> {
        let body = serde_json::to_vec(value)?;
        let mut headers = async_nats::HeaderMap::new();
        if let Some(id) = msg_id {
            headers.insert(async_nats::header::NATS_MESSAGE_ID, id);
        }
        self.js
            .publish_with_headers(subject, headers, body.into())
            .await?
            .await?;
        Ok(())
    }

    /// Fire-and-forget on core NATS (live UI updates; nothing to replay).
    pub async fn notify<T: Serialize>(&self, subject: String, value: &T) -> Result<()> {
        self.client
            .publish(subject, serde_json::to_vec(value)?.into())
            .await?;
        Ok(())
    }

    pub async fn consumer(
        &self,
        stream_name: &str,
        durable: &str,
        filter: &str,
    ) -> Result<pull::Stream> {
        let stream = self.js.get_stream(stream_name).await?;
        let consumer = stream
            .get_or_create_consumer(
                durable,
                pull::Config {
                    durable_name: Some(durable.to_owned()),
                    filter_subject: filter.to_owned(),
                    ack_policy: jetstream::consumer::AckPolicy::Explicit,
                    ack_wait: Duration::from_secs(30),
                    max_deliver: 20,
                    ..Default::default()
                },
            )
            .await?;
        Ok(consumer.messages().await?)
    }
}

/// Message id for an item: device, kind and sample time identify it.
pub fn item_msg_id(device_id: &str, item: &domain::Item) -> String {
    let k = match item {
        domain::Item::Reading(_) => "r".to_owned(),
        domain::Item::Sweep(_) => "s".to_owned(),
        // Two events of one kind can share a second (two console commands):
        // a short hash of the data keeps them apart; a re-sent copy still matches.
        domain::Item::Event(e) => format!(
            "e:{}:{}",
            e.kind,
            &domain::auth::sha256_hex(&e.data.to_string())[..8]
        ),
    };
    match item {
        domain::Item::Event(_) => {
            let (kind, h) = k.rsplit_once(':').expect("set above");
            format!("{device_id}:{kind}:{}:{h}", item.t())
        }
        _ => format!("{device_id}:{k}:{}", item.t()),
    }
}

impl Bus {
    /// Publish many messages, then wait for all the stream acks together.
    pub async fn publish_many(&self, msgs: Vec<(String, String, Vec<u8>)>) -> Result<usize> {
        let mut acks = Vec::with_capacity(msgs.len());
        for (subject, id, body) in msgs {
            let mut headers = async_nats::HeaderMap::new();
            headers.insert(async_nats::header::NATS_MESSAGE_ID, id.as_str());
            acks.push(
                self.js
                    .publish_with_headers(subject, headers, body.into())
                    .await?,
            );
        }
        let mut dupes = 0;
        for a in futures::future::join_all(acks.into_iter().map(|a| a.into_future())).await {
            if a?.duplicate {
                dupes += 1;
            }
        }
        Ok(dupes)
    }
}
