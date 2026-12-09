#!/usr/bin/env python3
"""Pretend to be a dock: provision, get a claim code, claim it into a site,
then upload signed readings, a sweep and the events of a dust case; then
exercise the console: edit the site, rename the device, Clean now through the
upload reply, acknowledge and annotate a case, and remove the device.

    python3 scripts/sim_dock.py --api http://localhost:8080 \
        --provision-token prov --console-token console

Standard library only. Uses the same signing as the firmware:
x-sig = hex(HMAC-SHA256(key, f"{ts}.{body}")).
"""
import argparse, hashlib, hmac, json, math, random, sys, time, urllib.request, urllib.error

def call(api, method, path, body=None, headers=None):
    data = None if body is None else (body if isinstance(body, bytes) else json.dumps(body).encode())
    req = urllib.request.Request(api + path, data=data, method=method, headers={"content-type": "application/json", **(headers or {})})
    try:
        with urllib.request.urlopen(req, timeout=30) as r:
            return r.status, json.loads(r.read() or b"null")
    except urllib.error.HTTPError as e:
        return e.code, json.loads(e.read() or b"null")

def signed(api, path, dev, key, payload):
    body = json.dumps(payload, separators=(",", ":")).encode()
    ts = str(int(time.time()))
    sig = hmac.new(key.encode(), f"{ts}.".encode() + body, hashlib.sha256).hexdigest()
    return call(api, "POST", path, body, {"x-device-id": dev, "x-ts": ts, "x-sig": sig})

def day_of_readings(t_end, hours=6, step=10):
    """Clear-ish morning; dust from the start, cleaned at the end."""
    out, t = [], t_end - hours * 3600
    while t < t_end:
        frac = (t - (t_end - hours * 3600)) / (hours * 3600)
        g = 950 * math.sin(math.pi * (0.25 + 0.5 * frac)) + random.uniform(-15, 15)
        pe = 20 * g / 1000
        dusty = frac < 0.8
        p = pe * (0.88 if dusty else 0.985)
        out.append({"k": "r", "t": int(t), "v": 17.5, "i": round(p / 17.5, 4), "p": round(p, 3), "pe": round(pe, 3),
                    "pr": round(p / pe, 3), "lo": round(100 * (1 - p / pe), 1), "gc": round(g), "gt": round(g * (0.9 if dusty else 1)),
                    "gs": round(g * 1.02), "gcs": round(g * 1.05), "el": 40.0, "sr": 0.9 if dusty else 1.0, "di": 22.0 if dusty else 1.0,
                    "tp": 42.0, "ta": 31.0, "vd": "dust" if dusty else "healthy", "cf": 85, "ac": "clean_scheduled" if dusty else "none",
                    "rb": "docked", "ly": 3})
        t += step
    return out

def mock_providers(port):
    """A fake Resend and Twilio that remembers what it was asked to send."""
    import threading, urllib.parse
    from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
    got = []
    class H(BaseHTTPRequestHandler):
        def log_message(self, *a): pass
        def do_POST(self):
            raw = self.rfile.read(int(self.headers.get("content-length") or 0)).decode()
            if self.path == "/emails":
                b = json.loads(raw); msg = {"channel": "email", "to": b["to"][0], "text": b["subject"] + "\n" + b["text"]}
            else:
                f = dict(urllib.parse.parse_qsl(raw)); to = f["To"]
                msg = {"channel": "whatsapp" if to.startswith("whatsapp:") else "sms", "to": to.removeprefix("whatsapp:"), "text": f["Body"]}
            fail = msg["to"].endswith("9999")
            got.append(msg)
            self.send_response(400 if fail else 201); self.send_header("content-type", "application/json"); self.end_headers()
            self.wfile.write(b'{"message":"bad number"}' if fail else b'{"id":"x"}')
    srv = ThreadingHTTPServer(("127.0.0.1", port), H)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    return got

def wait_for(got, n, secs=15):
    for _ in range(secs * 4):
        if len(got) >= n:
            return
        time.sleep(0.25)

def alerts_test(api, console, dev, key, site, port):
    got = mock_providers(port)
    s, r = call(api, "GET", "/v1/org/alerts", headers=console)
    print("alerts", s, r["channels"]); assert s == 200 and all(r["channels"].values()), "start the API with the mock URLs and keys"
    base = {"emailOn": True, "emailMembers": False, "emails": ["ops@example.com"], "smsOn": True, "whatsappOn": True, "includeSimulated": False}
    s, r = call(api, "PATCH", "/v1/org/alerts", {**base, "phones": ["98123"]}, console)
    print("bad phone ->", s, r); assert s == 400
    s, r = call(api, "PATCH", "/v1/org/alerts", {**base, "phones": []}, console)
    print("sms without a number ->", s); assert s == 400
    s, r = call(api, "PATCH", "/v1/org/alerts", {**base, "phones": ["+919800000001", "+919800009999"], "by": "sim"}, console)
    print("save alerts", s); assert s == 200 and r["settings"]["phones"] == ["+919800000001", "+919800009999"]

    s, r = call(api, "POST", "/v1/org/alerts/test", {"by": "sim"}, console)
    st = sorted((d["channel"], d["status"]) for d in r["deliveries"])
    print("test alert", s, st)
    assert s == 200 and st == [("email", "sent"), ("sms", "failed"), ("sms", "sent"), ("whatsapp", "failed"), ("whatsapp", "sent")]
    assert any(m["channel"] == "email" and "test" in m["text"].lower() for m in got)
    got.clear()

    t = int(time.time())
    wiring = {"k": "e", "t": t, "type": "verdict", "data": {"from": "healthy", "to": "wiring", "reason": "Output dropped 40% at full sun; reference cells normal."}}
    old_shade = {"k": "e", "t": t - 3 * 3600, "type": "verdict", "data": {"from": "healthy", "to": "shade", "reason": "Afternoon loss."}}
    dust = {"k": "e", "t": t + 1, "type": "verdict", "data": {"from": "healthy", "to": "dust", "reason": "Twin cell low."}}
    s, r = signed(api, "/v1/ingest", dev, key, {"device": dev, "fw": "2.0.0-sim", "items": [wiring, old_shade, dust]})
    assert s == 200
    wait_for(got, 5)
    time.sleep(2)  # nothing else should arrive
    print("wiring alert", sorted((m["channel"], m["to"]) for m in got))
    assert len(got) == 5 and all("wiring" in m["text"].lower() for m in got), got
    assert "Send a technician" in next(m["text"] for m in got if m["channel"] == "email")

    # Same event again: the case is already open, nobody hears twice.
    got.clear()
    s, r = signed(api, "/v1/ingest", dev, key, {"device": dev, "fw": "2.0.0-sim", "items": [{**wiring, "t": t + 5}]})
    time.sleep(3)
    print("repeat ->", len(got)); assert got == []

    # A clean that did not help.
    s, r = signed(api, "/v1/ingest", dev, key, {"device": dev, "fw": "2.0.0-sim", "items": [
        {"k": "e", "t": t + 10, "type": "clean_start", "data": {"trigger": "auto_dust", "pr": 0.8}},
        {"k": "e", "t": t + 250, "type": "recovery", "data": {"pre_pr": 0.8, "post_pr": 0.81, "recovered": False}}]})
    wait_for(got, 5)
    print("revised alert", len(got)); assert len(got) == 5 and all("did not" in m["text"] for m in got)

    s, r = call(api, "GET", "/v1/org/alerts", headers=console)
    print("log", len(r["log"]), r["log"][0]["status"]); assert len(r["log"]) >= 15
    s, _ = call(api, "PATCH", "/v1/org/alerts", {"emailOn": True, "emailMembers": True, "emails": [], "smsOn": False, "whatsappOn": False, "phones": []}, console)
    assert s == 200

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--api", default="http://localhost:8080")
    ap.add_argument("--provision-token", default="prov")
    ap.add_argument("--console-token", default="console")
    ap.add_argument("--device", default="dock-sim%04d" % random.randint(0, 9999))
    ap.add_argument("--mock-port", type=int, default=0,
                    help="run a fake Resend/Twilio here and test alerts (start the API with "
                         "RESEND_API_URL/TWILIO_API_URL=http://127.0.0.1:PORT and any keys)")
    a = ap.parse_args()
    api, dev = a.api.rstrip("/"), a.device

    s, r = call(api, "POST", "/v1/provision", {"device_id": dev, "kind": "dock"}, {"authorization": f"Bearer {a.provision_token}"})
    print("provision", s, r); assert s in (200, 201)
    key = r["key"]

    s, r = signed(api, "/v1/device/claim-code", dev, key, {})
    print("claim-code", s, r); assert s == 200
    code = r["code"]

    console = {"authorization": f"Bearer {a.console_token}"}
    s, r = call(api, "GET", f"/v1/claim/{code.lower()}", headers=console)
    print("peek", s, r); assert s == 200
    s, r = call(api, "POST", "/v1/claim", {"code": code, "name": "Roof dock", "site": {"name": f"Sim site {dev[-4:]}", "city": "Mumbai", "systemKw": 0.02}}, console)
    print("claim", s, r); assert s == 200
    site = r["siteId"]
    s, r = call(api, "POST", "/v1/claim", {"code": code, "siteId": site}, console)
    print("claim again ->", s); assert s in (404, 409)

    now = int(time.time())
    items = day_of_readings(now)
    t_clean = items[int(len(items) * 0.78)]["t"]
    items += [
        {"k": "e", "t": items[0]["t"], "type": "boot", "data": {}},
        {"k": "e", "t": items[0]["t"] + 5, "type": "inventory", "data": {"items": [
            {"slot": "ina226", "kind": "power", "serial": "0x40", "status": "ok"},
            {"slot": "ads1115", "kind": "adc", "serial": "0x48", "status": "ok"},
            {"slot": "ds18b20:0", "kind": "temp", "serial": "28ff4c1a01160302", "status": "ok"},
            {"slot": "box", "kind": "controlbox", "serial": "24:6F:28:AA:BB:CC", "status": "ok"}]}},
        {"k": "e", "t": items[0]["t"] + 600, "type": "verdict", "data": {"from": "watching", "to": "dust", "confidence": 85, "pr": 0.88, "reason": "Twin cell 10% under the clean cell; dust sensor +22%."}},
        {"k": "e", "t": t_clean, "type": "clean_start", "data": {"trigger": "auto_dust", "pr": 0.88}},
        {"k": "e", "t": t_clean + 240, "type": "clean_done", "data": {"trigger": "auto_dust", "misted": True, "duration_s": 238}},
        {"k": "e", "t": t_clean + 1500, "type": "recovery", "data": {"pre_pr": 0.88, "post_pr": 0.985, "recovered": True}},
        {"k": "s", "t": now - 600, "g": 900, "tc": 45, "voc": 21.4, "isc": 1.2, "pmax": 18.2, "vmp": 17.6, "imp": 1.03, "ff": 0.71,
         "rs": 0.4, "humps": 1, "pexp": 18.6, "ms": 900, "v": [0, 5, 10, 15, 17.6, 20, 21.4], "i": [1.2, 1.19, 1.17, 1.12, 1.03, 0.5, 0]},
    ]
    for k in range(0, len(items), 400):
        s, r = signed(api, "/v1/ingest", dev, key, {"device": dev, "fw": "2.0.0-sim", "items": items[k:k + 400]})
        print("ingest", s, r); assert s == 200
    # Replaying a batch is harmless: JetStream drops the duplicates.
    s, r = signed(api, "/v1/ingest", dev, key, {"device": dev, "fw": "2.0.0-sim", "items": items[:50]})
    print("replay", s, r["duplicates"]); assert r["duplicates"] == 50
    s, r = call(api, "POST", "/v1/ingest", b"{}", {"x-device-id": dev, "x-ts": str(now), "x-sig": "00" * 32})
    print("bad signature ->", s); assert s == 401

    # Console edits.
    s, r = call(api, "PATCH", f"/v1/sites/{site}", {"tariffInr": 8.5, "city": "Mumbai (Andheri)"}, console)
    print("edit site", s); assert s == 200 and r["site"]["tariff_inr"] == 8.5
    s, r = call(api, "PATCH", f"/v1/sites/{site}", {"lat": 123}, console)
    print("bad latitude ->", s); assert s == 400
    s, r = call(api, "PATCH", f"/v1/devices/{dev}", {"name": "Roof dock, east"}, console)
    print("rename device", s); assert s == 200

    # Clean now: queued, delivered in the next upload reply, reported back.
    s, r = call(api, "POST", f"/v1/devices/{dev}/commands", {"kind": "clean", "by": "sim"}, console)
    print("queue clean", s, r["command"]["status"]); assert s == 200 and r["command"]["status"] == "queued"
    cmd = r["command"]["id"]
    s, r = call(api, "POST", f"/v1/devices/{dev}/commands", {"kind": "clean"}, console)
    print("queue clean again -> already", r.get("already")); assert r.get("already") is True
    s, r = call(api, "POST", f"/v1/devices/{dev}/commands", {"kind": "dance"}, console)
    print("unknown command ->", s); assert s == 400
    t = int(time.time())
    s, r = signed(api, "/v1/ingest", dev, key, {"device": dev, "fw": "2.0.0-sim", "items": []})
    print("upload reply commands", r["commands"]); assert [c["id"] for c in r["commands"]] == [cmd]
    s, r = signed(api, "/v1/ingest", dev, key, {"device": dev, "fw": "2.0.0-sim", "items": []})
    assert r["commands"] == [], "a command is delivered once"
    s, r = signed(api, "/v1/ingest", dev, key, {"device": dev, "fw": "2.0.0-sim", "items": [
        {"k": "e", "t": t, "type": "command", "data": {"id": cmd, "kind": "clean", "status": "done", "result": "Robot started a clean."}},
        {"k": "e", "t": t, "type": "clean_start", "data": {"trigger": "console", "pr": 0.97}}]})
    assert s == 200
    for _ in range(20):
        time.sleep(0.5)
        s, r = call(api, "GET", f"/v1/devices/{dev}/commands", headers=console)
        if r["commands"][0]["status"] == "done":
            break
    print("command status", r["commands"][0]["status"], r["commands"][0]["result"]); assert r["commands"][0]["status"] == "done"

    # Case acknowledgement and notes.
    s, r = call(api, "GET", f"/v1/sites/{site}", headers=console)
    case = r["cases"][0]["id"]
    s, _ = call(api, "POST", f"/v1/sites/{site}/cases/{case}/ack", {"by": "sim"}, console); assert s == 200
    s, _ = call(api, "POST", f"/v1/sites/{site}/cases/{case}/notes", {"text": "Checked from the script.", "by": "sim"}, console); assert s == 200
    s, r = call(api, "GET", f"/v1/sites/{site}", headers=console)
    c0 = next(c for c in r["cases"] if c["id"] == case)
    print("case", c0["acked"]["by"], c0["notes"][0]["text"]); assert c0["acked"]["by"] == "sim" and len(c0["notes"]) == 1
    s, r = call(api, "GET", f"/v1/sites/{site}?day=2001-01-01", headers=console)
    print("day out of range ->", s); assert s == 400

    # Firmware update: upload a build, roll it out, the dock is offered it in
    # its upload reply, downloads it (signed GET), installs and comes back on it.
    ver = "9.%d.0" % random.randint(0, 99999)
    image = bytes([0xE9]) + bytes(random.getrandbits(8) for _ in range(70000))
    prov = {"authorization": "Bearer " + a.provision_token, "content-type": "application/octet-stream"}
    s, r = call(api, "POST", f"/v1/firmware/dock/{ver}?notes=script", image, prov)
    print("upload firmware", s); assert s == 200 and r["release"]["sha256"] == hashlib.sha256(image).hexdigest()
    s, r = call(api, "POST", "/v1/firmware/dock/1.0.0", b"not an image" * 100, prov)
    print("upload junk ->", s); assert s == 400
    s, r = call(api, "POST", f"/v1/devices/{dev}/firmware", {"version": "0.0.1"}, console)
    print("roll out missing build ->", s); assert s == 404
    s, r = call(api, "POST", f"/v1/devices/{dev}/firmware", {"version": ver, "by": "sim"}, console)
    print("roll out", s, r["rollout"]["status"]); assert s == 200 and r["rollout"]["status"] == "pending"
    s, r = signed(api, "/v1/ingest", dev, key, {"device": dev, "fw": "2.0.0-sim", "items": []})
    print("upload reply ota", r["ota"]); assert r["ota"]["version"] == ver and r["ota"]["size"] == len(image)
    ts = str(int(time.time()))
    sig = hmac.new(key.encode(), f"{ts}.".encode(), hashlib.sha256).hexdigest()
    req = urllib.request.Request(api + r["ota"]["path"], headers={"x-device-id": dev, "x-ts": ts, "x-sig": sig})
    with urllib.request.urlopen(req, timeout=30) as resp:
        got = resp.read(); sha_hdr = resp.headers["x-sha256"]
    print("download", len(got)); assert got == image and sha_hdr == hashlib.sha256(image).hexdigest()
    req = urllib.request.Request(api + r["ota"]["path"], headers={"x-device-id": dev, "x-ts": ts, "x-sig": "0" * 64})
    try:
        urllib.request.urlopen(req, timeout=30); assert False, "unsigned download must fail"
    except urllib.error.HTTPError as e:
        print("download bad signature ->", e.code); assert e.code == 401
    t = int(time.time())
    s, r = signed(api, "/v1/ingest", dev, key, {"device": dev, "fw": ver, "items": [
        {"k": "e", "t": t, "type": "ota", "data": {"version": ver, "status": "installed"}},
        {"k": "e", "t": t + 1, "type": "boot", "data": {"reason": "ota"}}]})
    assert s == 200 and r["ota"] is None
    for _ in range(20):
        time.sleep(0.5)
        s, r = call(api, "GET", "/v1/firmware", headers=console)
        ro = next(x for x in r["rollouts"] if x["deviceId"] == dev)
        if ro["status"] == "done":
            break
    print("rollout status", ro["status"]); assert ro["status"] == "done"
    s, r = call(api, "POST", f"/v1/devices/{dev}/firmware", {"version": ver}, console)
    print("roll out same version ->", s); assert s == 400
    s, _ = call(api, "DELETE", f"/v1/firmware/dock/{ver}", headers=prov); assert s == 200

    if a.mock_port:
        alerts_test(api, console, dev, key, site, a.mock_port)

    # Remove the device: it leaves the site and can be claimed again.
    s, r = call(api, "DELETE", f"/v1/devices/{dev}", headers=console)
    print("remove device", s); assert s == 200
    s, r = call(api, "GET", f"/v1/devices/{dev}", headers=console)
    print("device after removal ->", s); assert s == 404
    print(json.dumps({"device": dev, "key": key, "site": site}))

if __name__ == "__main__":
    main()
