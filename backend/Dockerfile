FROM rust:1.89-slim AS build
WORKDIR /src
COPY . .
RUN cargo build --release -p api

FROM debian:bookworm-slim
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates && rm -rf /var/lib/apt/lists/*
COPY --from=build /src/target/release/api /usr/local/bin/nexify-api
COPY migrations /migrations
ENV MIGRATIONS_DIR=/migrations
EXPOSE 8080
CMD ["nexify-api"]
