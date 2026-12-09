#!/usr/bin/env python3
"""End-to-end test of MQTT over TLS against a running API and broker.

    pip install paho-mqtt cryptography
    python3 scripts/mqtt_e2e.py --api http://localhost:8080 --broker localhost:8883

Checks: a dock gets its own certificate from a CSR (key never leaves it), uploads
over MQTT and gets the ingest reply, a bad signature is refused, the broker keeps
a dock off another dock's topics, a console command reaches the dock at once
("poke"), and a client without a certificate cannot connect.
"""
import argparse, hashlib, hmac, json, os, queue, ssl, sys, tempfile, time, uuid
sys.path.insert(0, os.path.dirname(__file__))
from sim_dock import call, signed
import paho.mqtt.client as mqtt
from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.x509.oid import NameOID

def provision(api, tok, dev):
    s, r = call(api, "POST", "/v1/provision", {"device_id": dev, "kind": "dock"}, {"authorization": f"Bearer {tok}"})
    assert s in (200, 201), (s, r)
    return r["key"]

def get_cert(api, dev, key):
    k = ec.generate_private_key(ec.SECP256R1())
    csr = x509.CertificateSigningRequestBuilder().subject_name(
        x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, "pretend-to-be-someone-else")])).sign(k, hashes.SHA256())
    s, r = signed(api, "/v1/device/mqtt", dev, key, {"csr": csr.public_bytes(serialization.Encoding.PEM).decode()})
    assert s == 200, (s, r)
    assert r["key"] is None, "the server must not make the key when given a CSR"
    cert = x509.load_pem_x509_certificate(r["cert"].encode())
    cn = cert.subject.get_attributes_for_oid(NameOID.COMMON_NAME)[0].value
    print("certificate CN", cn, "expires", cert.not_valid_after_utc.date()); assert cn == dev
    d = tempfile.mkdtemp()
    for name, data in [("ca", r["ca"]), ("cert", r["cert"]),
                       ("key", k.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption()).decode())]:
        open(f"{d}/{name}.pem", "w").write(data)
    return d, r

def connect(host, port, dev, certdir, with_cert=True):
    q = queue.Queue()
    c = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=f"{dev}-{uuid.uuid4().hex[:4]}")
    c.tls_set(ca_certs=f"{certdir}/ca.pem",
              certfile=f"{certdir}/cert.pem" if with_cert else None,
              keyfile=f"{certdir}/key.pem" if with_cert else None)
    c.on_message = lambda cl, u, m: q.put((m.topic, m.payload))
    ok = {}
    c.on_connect = lambda cl, u, f, rc, p=None: ok.setdefault("rc", rc)
    try:
        c.connect(host, port, 30)
    except (ssl.SSLError, OSError) as e:
        return None, q, str(e)
    c.loop_start()
    for _ in range(40):
        if "rc" in ok: break
        time.sleep(0.1)
    if ok.get("rc") is None or ok["rc"].is_failure:
        c.loop_stop(); return None, q, str(ok.get("rc"))
    return c, q, None

def up_payload(key, body, rid):
    b = json.dumps(body, separators=(",", ":")).encode()
    ts = str(int(time.time()))
    sig = hmac.new(key.encode(), f"{ts}.".encode() + b, hashlib.sha256).hexdigest()
    return f"{ts} {sig} {rid}\n".encode() + b

def wait(q, pred, secs=8):
    end = time.time() + secs
    while time.time() < end:
        try:
            t, p = q.get(timeout=max(0.05, end - time.time()))
        except queue.Empty:
            break
        j = json.loads(p)
        if pred(t, j): return j
    return None

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--api", default="http://localhost:8080")
    ap.add_argument("--broker", default="localhost:8883")
    ap.add_argument("--provision-token", default="prov")
    ap.add_argument("--console-token", default="console")
    a = ap.parse_args()
    api = a.api.rstrip("/"); host, port = a.broker.rsplit(":", 1); port = int(port)
    dev, other = "dock-mq%04d" % (os.getpid() % 10000), "dock-mo%04d" % (os.getpid() % 10000)
    key, okey = provision(api, a.provision_token, dev), provision(api, a.provision_token, other)

    s, r = signed(api, "/v1/device/whoami", dev, key, {})
    print("whoami mqtt", r.get("mqtt")); assert r.get("mqtt") is True
    certdir, info = get_cert(api, dev, key)
    print("topics", info["up"], info["down"], "url", info["url"])

    c, q, err = connect(host, port, dev, certdir)
    assert c, f"connect failed: {err}"
    c.subscribe(info["down"], qos=1); time.sleep(0.5)

    now = int(time.time())
    body = {"device": dev, "fw": "0.3.0", "items": [
        {"k": "e", "t": now, "type": "boot", "data": {}},
        {"k": "r", "t": now, "g": 800, "p": 15.2, "v": 17.5, "i": 0.87, "tc": 41, "pr": 0.97}]}
    c.publish(info["up"], up_payload(key, body, "r1"), qos=1)
    r = wait(q, lambda t, j: j.get("rid") == "r1")
    print("upload reply", {k: r.get(k) for k in ("ok", "events", "readings", "rid")} if r else None)
    assert r and r["ok"] is True and r["events"] == 1 and r["readings"] == 1

    bad = up_payload(key, body, "r2").replace(b" ", b" 00", 1)
    c.publish(info["up"], bad, qos=1)
    r = wait(q, lambda t, j: j.get("rid") == "r2")
    print("bad signature ->", r and r.get("status")); assert r and r["ok"] is False and r["status"] == 401

    # The broker keeps this dock off the other dock's topics.
    c.subscribe(f"nexify/{other}/down", qos=1)
    c.publish(f"nexify/{other}/up", up_payload(okey, {"device": other, "items": []}, "r3"), qos=1)
    s, _ = call(api, "GET", f"/v1/devices/{other}", headers={"authorization": f"Bearer {a.console_token}"})
    r = wait(q, lambda t, j: True, secs=3)
    print("other dock's topics ->", "nothing" if r is None else r); assert r is None

    # Console command: the dock is poked at once, uploads, gets the command.
    s, r = signed(api, "/v1/device/claim-code", dev, key, {})
    code = r["code"]
    console = {"authorization": f"Bearer {a.console_token}"}
    s, r = call(api, "POST", "/v1/claim", {"code": code, "name": "MQTT dock", "site": {"name": f"MQTT site {dev[-4:]}", "city": "Pune", "systemKw": 0.02}}, console)
    assert s == 200, (s, r)
    t0 = time.time()
    s, r = call(api, "POST", f"/v1/devices/{dev}/commands", {"kind": "clean", "by": "mqtt test"}, console); assert s == 200
    p = wait(q, lambda t, j: j.get("poke") is True)
    print(f"poke after {time.time() - t0:.2f}s"); assert p
    c.publish(info["up"], up_payload(key, {"device": dev, "fw": "0.3.0", "items": []}, "r4"), qos=1)
    r = wait(q, lambda t, j: j.get("rid") == "r4")
    print("commands", r["commands"]); assert r["commands"] and r["commands"][0]["kind"] == "clean"
    c.loop_stop(); c.disconnect()

    n, _, err = connect(host, port, dev, certdir, with_cert=False)
    print("without a certificate ->", "refused" if n is None else "CONNECTED"); assert n is None

    s, _ = call(api, "DELETE", f"/v1/devices/{dev}", headers=console)
    print("MQTT end to end: all passed")

if __name__ == "__main__":
    main()
