# Optional puzzle title translation

Kobo Logic Puzzles can translate existing puzzle titles into configurable languages
using a self-hosted LibreTranslate server. The puzzle server stores translations
in SQLite and never modifies a puzzle's original title, author, attribution,
solution, ID, or progress. No extra crawling of source sites is necessary.

## Enable translation

Use the optional overlay with your existing Compose deployment (run from the
repository root):

```sh
# Trusted-LAN deployment
docker compose -f apps/server/compose.example.yaml -f apps/server/compose.translation.yaml up -d

# OR authenticated deployment (retain the existing secure configuration)
docker compose -f apps/server/compose.secure.yaml -f apps/server/compose.translation.yaml up -d
```

For Arcane or any custom Compose stack, copy the server environment entries,
the `libretranslate` service and its model volume from
[compose.translation.yaml](compose.translation.yaml) into your existing stack.
Do not start a second puzzle server against the same SQLite volume.
Do not publish the translator's port; both containers communicate on the
existing default Compose network. No changes to the Caddy routes are needed.

The overlay enables English (`en`) and Dutch (`nl`) target languages and loads
English, Dutch, and Russian (`ru`) models. LibreTranslate may initially need to
download the models; the model volume preserves them between restarts.
The server continues to serve puzzles while the translator initializes or is unavailable.

If using a separately deployed translation service, enable translation and set
`TitleTranslation__BaseUrl` to its private base URL. The optional
`TitleTranslation__ApiKey` setting supports an authenticated instance.
Supply the key only to the server, not the plugin.

### Configuration

| Environment variable | Default | Description |
| --- | --- | --- |
| `TitleTranslation__Enabled` | `false` | Start the background translation worker |
| `TitleTranslation__BaseUrl` | `http://libretranslate:5000` | Provider base URL |
| `TitleTranslation__ApiKey` | unset | Optional API key |
| `TitleTranslation__TargetLanguages__0` | `en` | First target language |
| `TitleTranslation__TargetLanguages__1` | `nl` | Second target language |
| `TitleTranslation__BatchSize` | `16` | Max jobs selected per batch (1–100) |
| `TitleTranslation__DelayMilliseconds` | `250` | Delay between requests |
| `TitleTranslation__ScanIntervalSeconds` | `300` | Interval for discovering new titles |

Add or replace target-language indices to change the targets. Configure
`LIBRETRANSLATE_LANGUAGES` (or `LT_LOAD_ONLY` in a custom stack) with the desired
source and target language codes plus any pivot languages required by the
[available models](https://docs.libretranslate.com/guides/supported_languages/).
Source language is detected automatically for each title. English is normally
the pivot for languages that lack a direct model. The same setup supports
other scripts and languages without changing application code.

The overlay limits the translator to one CPU and one translation thread. Adjust
the CPU limit, model set, and delay for the resources available on your server.
The Docker image can be pinned with `LIBRETRANSLATE_IMAGE`.

### Operation and limitations

- Existing and newly imported titles are discovered in the background. Each
  distinct nonempty title (up to 1,024 characters) is translated at most once
  successfully per target, independent of how many puzzles share it.
- Titles containing non-ASCII characters are prioritized on initial backfill.
  Each request translates a single title, so a failed title cannot poison an
  otherwise successful batch.
- Failed titles retry after an hour; service outages also pause the worker for
  one minute. Translation requests never run on catalog, download or sync paths.
- The dashboard's **Title translations** section reports cached successful,
  pending and retry-scheduled distinct titles by language (not puzzle counts).
  Previously cached titles remain available if translation is disabled.
- On the Kobo select **Settings → Puzzle title language**. English is the
  default; Dutch and Original are available, and additional configured languages
  are advertised by the server. Missing translations fall back to the original.
  Sync now updates the translations of existing downloaded puzzles along with
  their metadata; no re-download is required. Translated titles are retained
  offline.
- Automatic language detection and machine translation are imperfect, especially
  for short names and wordplay. Choose Original to see the unmodified publisher
  title. Existing publisher titles (including those obtained from English source
  websites) are retained; the worker does not make additional publisher requests.
- Translation is limited to titles, not puzzle content, authors, or UI text.
  No puzzle boards or progress are sent to the translator.
