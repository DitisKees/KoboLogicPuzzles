# Database backups and recovery

The server stores the catalog, puzzle definitions, generated puzzles, synced progress and revisions, ratings, translations, duplicate and catalog history, and refresh state in SQLite. It normally uses WAL mode; **do not copy just the active database file** (nor copy its sidecars separately). The online backup engine reads the live database through SQLite, using small batches and a separate destination. It pauses between batches so other writers can continue. Depending on database size and write activity, backups still consume disk bandwidth and can take time; run them during quiet hours.

Backups include committed server data, not unsynced device moves or external files such as Compose, reverse-proxy settings, token digests and translation server configuration. Securely back those up separately. A database backup contains puzzle solutions and private progress: protect the directory and any downloaded copies.

## Configure Docker Compose

1. Create a dedicated backup folder **outside the live data volume**, preferably on another disk. The runtime user must be able to create and delete files there. Check its actual UID/GID with `docker compose exec -T server id`; do not assume all images use the same user. Set ownership and restrictive permissions accordingly (e.g. mode 0700). Do not share this directory with another server installation.
2. On that storage, create the empty marker file `.kobologicpuzzles-backup-target`. This intentionally prevents writes to an unmounted or accidentally selected location. If using a NAS, make sure it supports SQLite file locking and durable flushes; a local backup directory replicated to the NAS is preferable. Check that the actual storage is mounted before starting the container.
3. Add the following to the existing server service, preserving all other environment variables and volumes:

```yaml
environment:
  Backup__Directory: "/backups"
  Backup__Enabled: "true"
  Backup__Schedule: "03:00"
  Backup__TimeZone: "Europe/Amsterdam"
  Backup__Retention__Daily: "7"
  Backup__Retention__Weekly: "4"
  Backup__Retention__Monthly: "3"
volumes:
  - data:/data
  - type: bind
    source: /absolute/path/to/dedicated/backup-directory
    target: /backups
    bind:
      create_host_path: false
```

Recreate the service to apply the configuration. Backups themselves need no further restart or downtime. Existing installations are unchanged unless a directory is configured. The directory is not created by the application.

| Setting | Default | Description |
|---|---|---|
| `Backup__Directory` | Unset | Existing dedicated directory with marker; enables manual backups |
| `Backup__Enabled` | false | Enable automatic daily backups |
| `Backup__GroupWritable` | false | Publish verified backups and backup status files with Unix mode 0660; requires a trusted shared group and appropriate directory permissions |
| `Backup__Schedule` | 03:00 | Daily time in 24-hour HH:mm format |
| `Backup__TimeZone` | UTC | IANA/OS zone ID. For the Netherlands use Europe/Amsterdam |
| `Backup__TimeoutMinutes` | 30 | Maximum copy duration, also checked before publication; final integrity scan may take longer |
| `Backup__Retention__Daily` | 7 | Number of distinct days retained (minimum one) |
| `Backup__Retention__Weekly` | 4 | Number of distinct ISO weeks retained (zero disables this tier) |
| `Backup__Retention__Monthly` | 3 | Number of distinct months retained (zero disables this tier) |

The schedule catches up on the latest missed daily slot when the server starts, not every missed day. If an attempt fails, the dashboard reports it; retry manually or wait for the next daily slot. During a DST gap the next valid minute is used, and during an ambiguous hour standard time is used. Retention uses the configured local time zone: keep the newest completed backup in each of the most recent configured distinct daily, weekly and monthly buckets (union of all tiers, not necessarily their sum). Manual and CLI backups participate in retention; copy a file elsewhere if you want to keep it permanently. Only files with the application's generated backup naming convention are rotated, and only after a new verified snapshot succeeds. Never store other server instances' backups in this directory.

## Share backups with a trusted host user (Linux / OMV)

By default the database snapshots are private (mode 0600). If a regular host user or backup service needs read/write access, use a dedicated shared group rather than making the directory world-writable. The members of this group can read, alter, or delete backups, so add only trusted accounts. Copy snapshots before inspecting or modifying them; don't edit the retained originals.

1. Create a dedicated group (for example `sudo groupadd -f kobo-backups`) and add the intended host user (`sudo usermod -aG kobo-backups YOUR_USER`). Log out and back in for the new group membership to take effect. Get its numeric GID with `getent group kobo-backups`.
2. On the host, set the dedicated backup directory's owner to the container's actual UID (see above), its group to `kobo-backups`, and its mode to `2770` (setgid so new files inherit the shared group). Ensure the host user can traverse parent directories. The target marker must still exist. On rootless or user-namespace-remapped Docker, account for the mapped IDs.
3. Add the numeric host group ID under the existing Compose server service, and enable group-writable publication:

```yaml
services:
  server:
    group_add:
      - "YOUR_BACKUP_GROUP_GID"
    environment:
      Backup__GroupWritable: "true"
```

Merge the settings with the existing service and recreate it. Completed database snapshots and status JSON files now have owner/group read-write permission (0660); partial database files remain private during the copy and verification. Existing completed files are not changed automatically. To grant access to existing files, change their group to the shared group and set mode 0660 on completed database and status files only, while no backup is running. The marker may also be assigned the same group and mode. Never change ownership or permissions of the live database for this purpose.

## Use the dashboard

Open **Backups** in the management dashboard. It shows the last verified file, next scheduled time, retained files and sizes, latest attempt status and duration, and any reported errors. **Backup now** queues a background task; the page polls while open. Download a completed file if needed, or copy it from the backup folder. A lock next to the source database prevents overlap with CLI backups. Incomplete files are not offered for download or retention.

In Token mode the management port (8081 by default) alone exposes these endpoints. Never proxy them publicly, even with a device token; in LAN mode the dashboard is unauthenticated, so restrict it to a trusted network. Downloads are not encrypted by the application. Review [secure remote access](SECURE-REMOTE-ACCESS.md).

## CLI / OMV scheduling

For manual or external scheduling, configure the destination but optionally leave `Backup__Enabled: "false"`:

```bash
docker compose exec -T server dotnet KoboLogicPuzzles.Server.dll backup
```

To select an alternative existing, marked directory inside the container (mount it first):

```bash
docker compose exec -T server dotnet KoboLogicPuzzles.Server.dll backup --output /alternate-backups
```

The same verification and retention rules apply to the selected directory. The dashboard lists only its configured directory. The CLI does not start a second server or initialize/migrate the live database. Exit code 0 indicates a published, verified backup, 1 indicates failure or a busy lock, and 2 indicates invalid configuration. Schedule via an OMV task if desired; do not enable two schedules unless needed.

Backups are initially written to a hidden partial file, checked with SQLite integrity_check and flushed before atomic rename in the same directory. Failures do not rotate old backups. After an abrupt process or host failure, hidden partial files may remain; delete them only when no backup process is running. Monitor the backup status and available storage, and regularly copy verified snapshots off the host.

## Restore (offline)

There is intentionally no online restore endpoint.

1. Choose a verified standalone backup and make an independent copy. Use a server version supporting the backup's database schema (normally the same or a newer compatible version). If available, check the **copy** with `sqlite3 -readonly /path/to/copy.db 'PRAGMA integrity_check;'` (expected result: `ok`).
2. Stop the server service with `docker compose stop server`. Ensure no other server, backup CLI, or process accesses the data volume. Keep the existing database and all existing `-wal`, `-shm` and `-journal` files together in a separate recovery directory before replacing anything. Do not mix the restored database with old sidecars.
3. Copy the chosen standalone database into the stopped server's data volume at its exact configured path (default `/data/kobologicpuzzles.db`), preserving the app user's ownership and write permissions. Verify that no old sidecars remain at that path. The external volume name can be obtained from `docker volume inspect` or the Compose configuration. Do not delete the original recovery copy.
4. Start the server with `docker compose up -d server`. Check the health endpoint, dashboard catalog counts, several puzzle definitions and recent progress. Check a device's local unsynced moves before syncing: restoring an older server may roll back progress and revision numbers; conflicts can require manual resolution.
5. Periodically rehearse this process against an isolated test volume and server instance, without connecting real devices. A backup is not a guarantee of application-level recovery until tested.

If the live database is intact, do not restore merely to test backup creation. Restore a copy into an isolated volume instead.
