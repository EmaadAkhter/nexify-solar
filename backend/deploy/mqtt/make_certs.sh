#!/usr/bin/env bash
# Make the MQTT certificate authority and the broker's server certificate.
#
#   deploy/mqtt/make_certs.sh mqtt.example.com [more hostnames or IPs...]
#
# Writes deploy/mqtt/certs/ (never commit it):
#   ca.crt, ca.key       the CA. The API gets both (MQTT_CA_CERT, MQTT_CA_KEY) and
#                        signs each dock's own certificate with them. Keep ca.key secret.
#   server.crt, .key     the broker's TLS certificate, for the names given.
#
# Run it once. Running it again makes a new CA, and every dock then needs a new
# certificate (they ask for one by themselves within the hour).
set -euo pipefail
cd "$(dirname "$0")"
[ $# -ge 1 ] || { echo "usage: $0 BROKER_HOSTNAME [more names...]"; exit 1; }
mkdir -p certs && cd certs
if [ -f ca.key ]; then echo "certs/ca.key exists: delete certs/ first to start over"; exit 1; fi

openssl genpkey -algorithm EC -pkeyopt ec_paramgen_curve:P-256 -out ca.key   # PKCS#8, which the API reads
openssl req -x509 -new -key ca.key -sha256 -days 3650 -subj "/O=Nexify/CN=Nexify MQTT CA" \
  -addext "basicConstraints=critical,CA:TRUE" -addext "keyUsage=critical,keyCertSign,cRLSign" -out ca.crt

san=""
for n in "$@" localhost 127.0.0.1; do
  if [[ $n =~ ^[0-9.]+$ ]]; then san+="IP:$n,"; else san+="DNS:$n,"; fi
done
openssl genpkey -algorithm EC -pkeyopt ec_paramgen_curve:P-256 -out server.key
openssl req -new -key server.key -subj "/O=Nexify/CN=$1" -out server.csr
printf "subjectAltName=%s\nextendedKeyUsage=serverAuth\nkeyUsage=critical,digitalSignature\n" "${san%,}" > server.ext
openssl x509 -req -in server.csr -CA ca.crt -CAkey ca.key -CAcreateserial -days 825 -sha256 -extfile server.ext -out server.crt
rm -f server.csr server.ext ca.srl
chmod 600 ca.key server.key
# mosquitto runs as uid 1883 in its image
chmod 644 server.key 2>/dev/null || true

echo
echo "Done. For the API (one line each; \\n stands for a newline):"
echo "  MQTT_CA_CERT=$(awk '{printf "%s\\n", $0}' ca.crt)"
echo "  MQTT_CA_KEY=<contents of deploy/mqtt/certs/ca.key, same way>"
echo "  MQTT_URL=mqtts://$1:8883"
