#!/bin/sh
# Fly.io entry: NATS JetStream and the Nexify API on one machine.
# JetStream keeps its files on the Fly volume mounted at /data, so queued
# telemetry and commands survive restarts and deploys.
# NATS_DIR moves it elsewhere (Hugging Face Spaces has no volume: /tmp/nats).
set -e
dir="${NATS_DIR:-/data/nats}"
mkdir -p "$dir"
nats-server -js -sd "$dir" -a 127.0.0.1 -p 4222 &
nats=$!
nexify-api &
api=$!
# If either process stops, stop the other too so Fly restarts the machine.
trap 'kill $nats $api 2>/dev/null' TERM INT
while kill -0 $nats 2>/dev/null && kill -0 $api 2>/dev/null; do sleep 2; done
kill $nats $api 2>/dev/null || true
wait
exit 1
