#!/bin/sh
# Fly.io entry: NATS JetStream and the Nexify API on one machine.
# JetStream keeps its files on the Fly volume mounted at /data, so queued
# telemetry and commands survive restarts and deploys.
set -e
mkdir -p /data/nats
nats-server -js -sd /data/nats -a 127.0.0.1 -p 4222 &
nats=$!
nexify-api &
api=$!
# If either process stops, stop the other too so Fly restarts the machine.
trap 'kill $nats $api 2>/dev/null' TERM INT
while kill -0 $nats 2>/dev/null && kill -0 $api 2>/dev/null; do sleep 2; done
kill $nats $api 2>/dev/null || true
wait
exit 1
