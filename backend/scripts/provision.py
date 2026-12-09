#!/usr/bin/env python3
"""Provision a dock: register it with the API and write its key into it.

With the dock on USB (needs `pip install pyserial`):
    python3 scripts/provision.py --api https://api.example.com --token $PROVISION_TOKEN --port /dev/ttyUSB0

Without pyserial: type `id` in the dock's serial monitor, then
    python3 scripts/provision.py --api ... --token ... --device dock-246f28aabbcc
and paste the two `pair ...` lines it prints into the serial monitor.

The key is shown once. The server does not store it; it can derive it again
from DEVICE_MASTER_KEY, so re-running this for an unclaimed dock is safe.
"""
import argparse, json, re, sys, time, urllib.request, urllib.error


def provision(api, token, device, kind):
    req = urllib.request.Request(f"{api}/v1/provision", data=json.dumps({"device_id": device, "kind": kind}).encode(),
                                 method="POST", headers={"content-type": "application/json", "authorization": f"Bearer {token}"})
    try:
        with urllib.request.urlopen(req, timeout=20) as r:
            return json.loads(r.read())
    except urllib.error.HTTPError as e:
        sys.exit(f"provision failed: HTTP {e.code} {e.read().decode(errors='replace')}")


def serial_session(port):
    import serial  # pyserial
    s = serial.Serial(port, 115200, timeout=0.5)
    time.sleep(0.3)
    s.reset_input_buffer()

    def cmd(line, wait=1.5):
        s.write((line + "\n").encode())
        end, out = time.time() + wait, b""
        while time.time() < end:
            out += s.read(512)
        return out.decode(errors="replace")
    return s, cmd


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--api", required=True, help="API base, e.g. https://api.example.com")
    ap.add_argument("--token", required=True, help="PROVISION_TOKEN of the API")
    ap.add_argument("--port", help="serial port of the dock (needs pyserial)")
    ap.add_argument("--device", help="device id, if not reading it over serial")
    ap.add_argument("--kind", default="dock", choices=["dock", "box", "node"])
    a = ap.parse_args()
    api = a.api.rstrip("/")

    if a.port:
        s, cmd = serial_session(a.port)
        m = re.search(r"device id\s+(\S+)", cmd("id"))
        if not m:
            sys.exit("could not read the device id: is the dock running firmware 0.2.0 or later?")
        device = m.group(1)
    elif a.device:
        device, s, cmd = a.device, None, None
    else:
        sys.exit("give --port or --device")

    r = provision(api, a.token, device, a.kind)
    print(f"registered {r['device_id']} ({r['kind']}), key version {r['key_ver']}")
    lines = [f"pair url {api}", f"pair key {r['key']}"]
    if cmd:
        for line in lines:
            print(cmd(line).strip())
        print(cmd("id").strip())
        s.close()
        print("done: the dock now signs its uploads. Pair the control box, then add the dock in the console.")
    else:
        print("type these into the dock's serial monitor:")
        for line in lines:
            print("   ", line)


if __name__ == "__main__":
    main()
