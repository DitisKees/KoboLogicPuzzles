"""Check the committed trust bundle against reviewed fingerprints and expiry."""
import hashlib
import json
import re
import ssl
import subprocess
from pathlib import Path

HERE = Path(__file__).resolve().parent

def main():
    records = json.loads((HERE / "certificates/roots.json").read_text())["roots"]
    header = (HERE / "overlay/TrustRoots.h").read_text()
    pems = re.findall(r"-----BEGIN CERTIFICATE-----\n[\s\S]*?-----END CERTIFICATE-----\n", header)
    if len(pems) != len(records) or len(pems) > 20:
        raise SystemExit("Unexpected root count")
    assert len({r["sha256"] for r in records}) == len(records), "Duplicate certificate"
    assert {"ISRG_Root_X1", "ISRG_Root_X2"} <= {r["name"] for r in records}, "Missing Let's Encrypt roots"
    for pem, record in zip(pems, records):
        fingerprint = hashlib.sha256(ssl.PEM_cert_to_DER_cert(pem)).hexdigest()
        if fingerprint != record["sha256"]:
            raise SystemExit(f"Root fingerprint mismatch: {record['name']}")
        # Fail before an expiration can break updates on installed devices.
        subprocess.run(["openssl", "x509", "-noout", "-checkend", str(90*86400)],
                       input=pem, text=True, check=True, stdout=subprocess.DEVNULL)
    print(f"Verified {len(pems)} root fingerprints and expiration dates")

if __name__ == "__main__":
    main()
