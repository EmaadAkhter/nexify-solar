# Hugging Face Space (Docker SDK): runs a prebuilt Nexify API plus NATS.
# The Space holds only the compiled program, never the source. Build and upload
# with deploy/hf/push.py.
FROM debian:bookworm-slim
COPY --from=nats:2.11 /nats-server /usr/local/bin/nats-server
COPY --chmod=755 nexify-api /usr/local/bin/nexify-api
COPY migrations /migrations
COPY --chmod=755 fly-start.sh /usr/local/bin/start
ENV MIGRATIONS_DIR=/migrations BIND=0.0.0.0:7860 NATS_URL=nats://127.0.0.1:4222 \
    NATS_DIR=/tmp/nats RUST_LOG=info,sqlx=warn \
    TZ_OFFSET_MIN=330 CONSOLE_ORG=nexify-demo SIMULATOR=on SAMPLE_S=30 \
    ROLLUP_FLUSH_MS=15000 DB_POOL=5
USER 1000
EXPOSE 7860
CMD ["/usr/local/bin/start"]
