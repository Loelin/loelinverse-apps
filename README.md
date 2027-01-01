# Loelinverse Tactility Apps

App Hub repository for Loelinverse's Tactility apps, published with
[TactilityAppPublisher](https://github.com/TactilityProject/TactilityAppPublisher) to GitHub Pages at
**[repo.loelinverse.com](https://repo.loelinverse.com)**.

## Apps

| App | ID | Version | Platforms | Summary |
| --- | --- | --- | --- | --- |
| [RosePlanner](Apps/RosePlanner) | `com.loelin.roseplanner` | 0.19.0 (code 21) | `esp32p4`, `esp32s3` | Ortholinear calendar & Day view |
| [RoseProcessor](Apps/RoseProcessor) | `com.loelin.roseprocessor` | 0.1.1 (code 2) | `esp32p4`, `esp32s3` | Markdown WYSIWYG word processor |

Both apps target SDK `0.12.0-dev`, so the publisher files them under the `develop/0.12` catalog.

## Add this repository on a device

In Tactility, open **App Hub → Repositories** and add:

```
https://repo.loelinverse.com/apps
```

The App Hub picks the catalog for the firmware's branch and version. For `0.12.0-dev` builds the files are:

- `https://repo.loelinverse.com/apps/develop/0.12/index.json` — first page of all apps
- `https://repo.loelinverse.com/apps/develop/0.12/list-esp32p4-1.json` — apps for ESP32-P4 devices
- `https://repo.loelinverse.com/apps/develop/0.12/list-esp32s3-1.json` — apps for ESP32-S3 devices
- `https://repo.loelinverse.com/apps/develop/0.12/<app-id>.json` — app details, with the icon and `.app` package next to it

The Pages site only contains these catalog files; there is no web page at the site root.

## Repository layout

```
Apps/
  RosePlanner/          # native Tactility calendar app + roseplanner-reminder-module
  RoseProcessor/        # native Tactility app (Markdown word processor)
    Libraries/Gfx/      # Gfx library vendored for RoseProcessor (Apache-2.0)
.github/workflows/
  main.yml              # calls TactilityAppPublisher's reusable workflow
tt.py, tt, tt.ps1       # Tactility developer tools (v1.5.3)
```

Each folder under `Apps/` is one app with its own `manifest.properties`, `CMakeLists.txt`, source tree and
icons. `build/`, `sdkconfig`, and `.tactility/` are local-only and ignored by git.

## Build and test locally

Requirements: Python 3.11+ and ESP-IDF v6.1 exported in the shell for firmware builds.

```sh
./tt app build --path Apps/RosePlanner -a esp32p4     # or -a esp32s3
./tt app build --path Apps/RoseProcessor -a esp32p4   # or -a esp32s3

# Host-side RosePlanner logic tests (no ESP-IDF needed)
Apps/RosePlanner/tests/run.sh
```

The packaged `.app` files are written to `Apps/<App>/build/`.

## Publishing

`.github/workflows/main.yml` calls `TactilityProject/TactilityAppPublisher/.github/workflows/publish.yml@main`
with `target: pages` and `publish_branches: main`.

- **Pull requests** check that every changed app bumps `version.code` and changes `version.name`, then build the apps
  for the platforms in their manifests.
- **Pushes to `main`** build and bundle the apps, publish the catalog to GitHub Pages, and deploy it.

To release a change to an app:

1. Bump `version.name` and `version.code` in its `manifest.properties`.
2. Keep `description.short` at 32 characters or fewer.
3. Keep every app on the same SDK catalog (`target.sdk`).
4. Merge to `main`.

### Custom domain

The GitHub Pages custom domain is `repo.loelinverse.com`. DNS for `loelinverse.com` is managed at Cloudflare;
the record needed for GitHub Pages is:

| Type | Name | Value |
| --- | --- | --- |
| CNAME | `repo` | `loelin.github.io` |

Use DNS-only (grey cloud) first so GitHub can verify the domain and issue its TLS certificate, then optionally
turn the Cloudflare proxy on with SSL mode **Full (strict)**.

## Credits

- [Tactility](https://tactilityproject.org/) and [TactilityAppPublisher](https://github.com/TactilityProject/TactilityAppPublisher)
  (Apache-2.0).
- `Apps/RoseProcessor/Libraries/Gfx` is vendored from TactilityApps under Apache-2.0; see its `LICENSE.md` and
  `Licenses/` folder.
