# Public trust anchors

TrustRoots.h embeds a reviewed, intentionally limited PEM selection from the
Mozilla NSS root store distributed by Debian's ca-certificates package. The
root certificate public data and SHA-256 DER fingerprints are recorded in
roots.json. ISRG Root X1 and X2 cover Let's Encrypt, with additional Sectigo,
USERTrust, DigiCert and Microsoft roots for common public services and GitHub
release delivery. This is not the entire desktop trust store. The device never
downloads dynamic CA material from an unverified endpoint.

Review the selection against the official Mozilla/curl CA list, CA expiration,
revocation/distrust announcements and GitHub release delivery before shipping.
To revise, take PEM certificates from a verified OS or Mozilla trust store,
update TrustRoots.h and roots.json in the same reviewed PR, then run
`python apps/esp32/check_roots.py`. Do not trust a certificate obtained from
the unverified endpoint itself. Never include a private key. The bundle is
updated in firmware releases and is independent of the optional SD trust
override used only for the puzzle server.
