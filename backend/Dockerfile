# Nexify API: one binary (HTTP + event workers). Build context: backend/.
FROM rust:1-slim-bookworm AS build
WORKDIR /src
# Dependencies first, so code changes don't rebuild the whole tree.
COPY Cargo.toml Cargo.lock ./
COPY crates/domain/Cargo.toml crates/domain/
COPY crates/store/Cargo.toml crates/store/
COPY crates/workers/Cargo.toml crates/workers/
COPY crates/api/Cargo.toml crates/api/
RUN for c in domain store workers; do mkdir -p crates/$c/src && echo "" > crates/$c/src/lib.rs; done \
 && mkdir -p crates/api/src && echo "fn main() {}" > crates/api/src/main.rs \
 && cargo build --release -p api && rm -rf crates/*/src
COPY crates crates
RUN touch crates/*/src/*.rs && cargo build --release -p api

# Small runtime: glibc + CA certificates, no shell, runs as a non-root user.
FROM gcr.io/distroless/cc-debian12:nonroot
COPY --from=build /src/target/release/api /usr/local/bin/nexify-api
COPY migrations /migrations
ENV MIGRATIONS_DIR=/migrations BIND=0.0.0.0:8080 RUST_LOG=info
EXPOSE 8080
# Health: GET /v1/health (docker-compose and the load balancer check it).
ENTRYPOINT ["/usr/local/bin/nexify-api"]
