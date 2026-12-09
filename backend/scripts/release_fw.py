#!/usr/bin/env python3
"""Upload a dock firmware build so the console can roll it out over the air.

    cd firmware/dock && pio run          # builds .pio/build/dock/firmware.bin
    python3 backend/scripts/release_fw.py --api https://YOUR-API --token $PROVISION_TOKEN \\
        --notes "Fixes the dusk clean timing"

The version comes from firmware/dock/src/version.h (FW_VERSION): bump it before
every release, because a dock is only offered a version it isn't running.
Then open the console, Firmware, and press Update on a dock (or Update all).
Uploading the same version again replaces that build.
"""
import argparse, hashlib, os, re, sys, urllib.error, urllib.parse, urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--api", required=True, help="backend base URL")
    ap.add_argument("--token", default=os.environ.get("PROVISION_TOKEN"), help="the backend's PROVISION_TOKEN")
    ap.add_argument("--bin", default=os.path.join(ROOT, "firmware/dock/.pio/build/dock/firmware.bin"))
    ap.add_argument("--version", help="default: FW_VERSION from firmware/dock/src/version.h")
    ap.add_argument("--notes", default="")
    ap.add_argument("--by", default="")
    a = ap.parse_args()
    if not a.token:
        sys.exit("Give --token or set PROVISION_TOKEN.")
    version = a.version
    if not version:
        src = open(os.path.join(ROOT, "firmware/dock/src/version.h")).read()
        m = re.search(r'#define\s+FW_VERSION\s+"([^"]+)"', src)
        if not m:
            sys.exit("FW_VERSION not found in version.h; pass --version.")
        version = m.group(1)
    image = open(a.bin, "rb").read()
    if not image or image[0] != 0xE9:
        sys.exit(f"{a.bin} is not an ESP32 app image (use firmware.bin, not the merged file).")
    q = urllib.parse.urlencode({k: v for k, v in (("notes", a.notes), ("by", a.by)) if v})
    url = f"{a.api.rstrip('/')}/v1/firmware/dock/{urllib.parse.quote(version)}" + (f"?{q}" if q else "")
    req = urllib.request.Request(url, data=image, method="POST", headers={
        "authorization": f"Bearer {a.token}", "content-type": "application/octet-stream"})
    try:
        with urllib.request.urlopen(req, timeout=120) as r:
            r.read()
    except urllib.error.HTTPError as e:
        sys.exit(f"Upload refused ({e.code}): {e.read().decode(errors='replace')}")
    print(f"Uploaded dock firmware {version}: {len(image)} bytes, sha256 {hashlib.sha256(image).hexdigest()}")
    print("Roll it out from the console: Firmware → Update.")

if __name__ == "__main__":
    main()
