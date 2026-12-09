//! Runs against a real CockroachDB when NEXIFY_TEST_DATABASE_URL is set, e.g.
//!   docker compose up -d cockroach
//!   NEXIFY_TEST_DATABASE_URL=postgresql://root@127.0.0.1:26257/nexify?sslmode=disable cargo test -p store --test live

use store::*;

async fn store() -> Option<Store> {
    let url = std::env::var("NEXIFY_TEST_DATABASE_URL").ok()?;
    let dir = concat!(env!("CARGO_MANIFEST_DIR"), "/../../migrations");
    Some(Store::connect(&url, Some(dir)).await.expect("connect"))
}

#[tokio::test]
async fn roundtrip() {
    let Some(st) = store().await else { return };
    st.ping().await.unwrap();
    let dev = format!("test-{}", uuid::Uuid::new_v4().simple());
    let now = domain::time::now();

    // registry + claim
    assert!(st.register_device(&dev, "dock", 1).await.unwrap());
    assert!(!st.register_device(&dev, "dock", 1).await.unwrap());
    let code = domain::auth::new_claim_code();
    assert!(st.put_claim_code(&code, &dev).await.unwrap());
    assert_eq!(
        st.claim_code_device(&code).await.unwrap().as_deref(),
        Some(dev.as_str())
    );
    st.ensure_org("org-t", "Test").await.unwrap();
    assert_eq!(
        st.claim_device(&dev, "org-t", "site-t", "Roof", "test")
            .await
            .unwrap(),
        ClaimResult::Claimed
    );
    assert_eq!(
        st.claim_device(&dev, "org-x", "site-x", "Other", "test")
            .await
            .unwrap(),
        ClaimResult::AlreadyClaimed(Some("org-t".into()))
    );
    assert!(
        st.site_devices("site-t")
            .await
            .unwrap()
            .iter()
            .any(|d| d.device_id == dev)
    );

    // telemetry
    for k in 0..5 {
        let r = domain::Reading {
            t: now - 50 + k * 10,
            p: Some(10.0 + k as f32),
            vd: domain::Verdict::Dust,
            ..Default::default()
        };
        st.insert_reading(&dev, &r).await.unwrap();
    }
    let got = st.readings(&dev, now - 100, now + 1).await.unwrap();
    assert_eq!(got.len(), 5);
    assert!(got[0].t < got[4].t, "oldest first");
    assert_eq!(got[0].vd, domain::Verdict::Dust);

    let sw = domain::Sweep {
        t: now,
        voc: Some(21.0),
        v: vec![0.0, 21.0],
        i: vec![1.0, 0.0],
        ..Default::default()
    };
    st.insert_sweep(&dev, &sw).await.unwrap();
    assert_eq!(
        st.recent_sweeps(&dev, 5, 1).await.unwrap()[0].v,
        vec![0.0, 21.0]
    );

    let e = domain::DeviceEvent {
        t: now,
        kind: "boot".into(),
        data: serde_json::json!({"x":1}),
    };
    st.insert_event(&dev, &e).await.unwrap();
    st.insert_event(&dev, &e).await.unwrap(); // redelivery overwrites
    assert_eq!(st.recent_events(&dev, 10).await.unwrap().len(), 1);

    let state = DeviceStateRow {
        device_id: dev.clone(),
        verdict: Some("dust".into()),
        ..Default::default()
    };
    st.upsert_state(&state).await.unwrap();
    assert_eq!(
        st.state(&dev).await.unwrap().unwrap().verdict.as_deref(),
        Some("dust")
    );
}
