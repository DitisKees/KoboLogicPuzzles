# Secure remote synchronization

Use this mode before exposing any puzzle API to an untrusted network. The existing LAN-only deployment is unchanged and **must not be forwarded publicly**. Device tokens protect all puzzle downloads (including personal collections), progress and restore. They do not create independent user libraries.

## 1. Device credentials

Create one 256-bit random token per device on a trusted Linux machine with OpenSSL. Run from a private working directory; do not paste raw tokens into shell history, URLs, Compose files or logs.

```sh
umask 077
token=$(openssl rand -hex 32)
digest=$(printf '%s' "$token" | sha256sum | cut -d' ' -f1)
printf 'kobo:%s\n' "$digest" > puzzle_tokens
printf '%s\n' "$token" > server-token.txt
unset token digest
```

The server file is one `device-name:SHA256-of-exact-64-hex-character-token` per line, up to 64 devices. Names use ASCII letters/digits, underscores and hyphens. To add a device, generate a different token and append a digest line using a unique device name. Never copy the raw token to the server's digest file. Do not commit these files. Make the digest file readable by the container's existing nonroot user (check `docker run --rm --entrypoint id IMAGE`; grant only necessary host permissions). Mount it read-only. Raw token storage on Kobo USB-accessible media is not a hardware vault. Remove the staging file after importing.

To rotate, add a new named digest, restart, provision the new token and verify it, then remove the old digest and restart again. To revoke, remove the named digest and restart immediately. Keep at least one valid entry or stop the service; an empty/invalid file prevents startup. Check a revoked token returns 401. Secret changes take effect after restart, not hot reload.

## 2. Docker networking and server configuration

The standalone [secure Compose example](compose.secure.yaml) uses an external SQLite volume. Run only one server per data volume. Configure desired source, generator and filter settings using the [LAN Compose example](compose.example.yaml) as a reference.

Create a dedicated reverse-proxy network for this server and Caddy (or set `PUZZLE_PROXY_NETWORK` to an existing dedicated network). Connect the separate Caddy container to it persistently through its Compose definition. Both listener ports are reachable by network peers, even without host port publication, so do not attach unrelated applications or management containers.

```sh
docker network create puzzle-proxy
docker volume create kobo-kobologicpuzzles-data
docker compose -f compose.secure.yaml config
docker compose -f compose.secure.yaml up -d
```

Place the digest file beside the Compose file, or set `PUZZLE_TOKEN_FILE` to its absolute path. Set `KOBOLOGICPUZZLES_IMAGE` to a verified image containing Token mode. The server workflow publishes GHCR images only from `main`; pull-request builds are tested but not published. The server runs as its existing unprivileged user, with all Linux capabilities dropped and no-new-privileges. The default Docker network permits outbound publisher requests; the shared proxy network provides Caddy-to-server access.

Token mode uses two distinct listener ports. `8080` is the client API only (authenticated, no management/static/health routes); `8081` is an unauthenticated private management listener (dashboard, status and health; no client routes). The example does not publish 8080, and publishes 8081 **only on host loopback** for administration via SSH. Use `ssh -L 8081:127.0.0.1:8081 your-omv-host`, then open `http://localhost:8081/`. The management listener is intentionally LAN/trusted-admin-network based, not authenticated by device tokens. Do not route it on a public virtual host or expose it to untrusted Docker peers. An optional LAN-only reverse proxy is possible but must have an independently enforced firewall/listener boundary; private DNS alone is not protection.

Settings:

| Setting | Default | Description |
| --- | --- | --- |
| Authentication__Mode | Lan | Token is mandatory for this deployment |
| Authentication__TokenFile | none | Digest file, required in Token mode |
| Authentication__ManagementPort | 8081 | Private management listener; must differ from client port |
| Authentication__RequestsPerMinute | 180 | Per device fixed-window request budget |
| Authentication__AnonymousPerMinute | 120 | Per bounded immediate-peer bucket |
| Authentication__ConcurrentRequests | 4 | Server-wide concurrent request limit |
| Authentication__TimeoutSeconds | 120 | Cooperative request timeout |

A configured token file with LAN mode is rejected instead of silently disabling authentication. Proxy clients share Caddy's anonymous bucket. Forwarded IP headers are deliberately not trusted; authenticated budgets partition by device name. Body limits are 16 MiB for progress uploads, 1 MiB otherwise; existing per-endpoint batch/pagination/filter validation still applies. These limits are configurable only where indicated; adjust after measuring real syncs. The client caps responses at 16 MiB (64 MiB for restore). Very large restores may require future pagination; don't assume arbitrary-sized restores will succeed. Rate limiting is not volumetric DDoS protection.

## 3. Caddy, DNS and HTTPS

Use a separate Caddy container, such as an existing official Caddy Docker image deployment. Caddy is not bundled in the server image; no custom Caddy build, DNS module or external authentication service is required for this configuration. [Caddyfile.secure.example](Caddyfile.secure.example) provides an exact method/path allowlist and matches the backend upload limits (16 MiB for progress uploads, 64 KiB for conditional metadata requests and 1 MiB for other POST requests). Replace the illustrative hostname with your public DNS name (for example `puzzles.myhome.duckdns.org`) and import the site block into your existing Caddyfile. Do not add a blanket proxy for the API, static files or management listener. Validate with `caddy validate --config /etc/caddy/Caddyfile` before reload. Existing installations should add the exact POST `/api/v2/puzzles/metadata` route and its request-body limit from the example for faster metadata sync. Without this addition, the Kobo automatically uses the compatible GET endpoint.

Use a public A record pointing to your router, and an AAAA record only if the IPv6 firewall and routing are configured correctly. DuckDNS nested names may already resolve to your registered address; check public resolution. Caddy issues individual public certificates automatically with HTTP-01/TLS-ALPN-01 (depending on port availability), no wildcard required. Forward only the existing Caddy ports (TCP 443 and TCP 80 if needed for validation/redirect). Never forward 8080/8081. If your ISP uses CGNAT, public inbound access may not be possible; solve that separately before exposing anything.

For split DNS in Pi-hole, add a Local DNS record for the exact public hostname pointing to your Caddy host's private LAN IP. Ensure the Kobo receives Pi-hole as its DNS resolver and handle IPv6/AAAA consistently. Public DNS must still resolve externally. Verify `nslookup puzzles.myhome.duckdns.org` locally and externally; compare with expected addresses. The same hostname and trusted certificate work from either network. NAT loopback/hairpin NAT is an alternative if the router supports it: resolve the public IP locally and test the HTTPS URL. Local DNS can keep sync available during an internet outage while the TLS certificate remains valid. Public certificate renewal still needs internet connectivity.

## 4. Kobo

In Tools → Kobo Logic Puzzles → Settings, enter the final HTTPS URL (DNS hostname, optional explicit port or base path). A publicly trusted certificate and correct device date/time are required. IP-literal HTTPS and private CAs are not supported. Existing LAN HTTP without a token remains available only with LAN mode.

Select API access token → Import from USB file after copying `server-token.txt` into `.adds/koreader/kobologicpuzzles/` (the data directory, not the plugin folder). Alternatively enter the token manually in the masked input. The token is stored separately in `server-credential.json` bound to the HTTPS origin. Import attempts to remove the staging file; remove any remaining copy. Changing server origin clears the previous credential. The GitHub updater token is independent. Use Test connection before syncing; this reads capabilities only.

## 5. Verify before internet exposure

- Keep router access closed until the server, Caddy and Kobo have been tested locally.
- With curl, check HTTPS capabilities without a token returns 401; incorrect/revoked tokens also return 401. Use a valid token securely (e.g. a protected curl config file, not shell history) and verify capabilities returns 200. No redirects should be necessary.
- Verify /, /dashboard, /health, /api/v2/dashboard, /api/v2/hashi/status, /api/v2/akari/status, unknown paths and wrong methods are denied by the public Caddy host, even with a valid token. Check both IPv4 and IPv6 and ensure direct 8080/8081 access is impossible externally.
- Test local Pi-hole resolution and the real Kobo with Wi-Fi; sync multiple games, download, play offline, sync progress, and restore into a clean test data directory. Verify existing progress, revision conflicts and updater continue working. Test invalid token and invalid certificate failure; never disable certificate verification.
- Test again from an external mobile hotspot, using exactly the same URL. Revoke a test device token and verify it stops working after restart.
- Observe rate limits/timeouts and check that normal large-board syncs work. Do not enable public exposure until these checks pass. Keep the backend and Caddy updated and maintain SQLite backups.

An authenticated device can modify shared progress and download all licensed collections. Only authorize your own devices. Protect the management network and proxy configuration; TLS terminates at Caddy and traffic on the dedicated backend network is trusted.
