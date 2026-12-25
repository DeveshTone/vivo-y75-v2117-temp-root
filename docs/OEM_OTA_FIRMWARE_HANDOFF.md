# HANDOFF — Retrieve official vivo firmware package via the manufacturer's OTA service

> Device: vivo Y75 4G (model V2117), user-owned, India retail unit.
> **Read-only work only.** No device modification, no flashing, no bootloader
> work. Pure protocol analysis against the OEM's own public endpoints.
> Status: **COMPLETED — official full package URL and hashes obtained** (see
> [Results](#results-completed) below).

## CONTEXT

My device runs software build `PD2150F_EX_A_38.21.9`, but no public mirror hosts
a package for this exact build (mirrors top out at `38.21.2`). I need the
official full firmware/OTA package for my exact build from vivo's official
software-update servers — the same channel the stock Updater app
(`com.bbk.updater`, `v3.1.6.8_eu`) on my own device uses when it checks for
updates. Purpose: verify my device's kernel/platform configuration against the
manufacturer's official release for compatibility research.

Absolutely no device modification, no flashing, no bootloader work. Pure
protocol analysis against the OEM's own public endpoints.

## VERIFIED DEVICE FACTS (via adb, read-only)

- Model: `PD2150F_EX` (`ro.vivo.product.model`), OEM model `PD2150CF_EX`,
  public model `V2117`
- hw version: `PD2150F_EXMA` ; country: `IN` ; language: `en_US`
- Current build: `PD2150F_EX_A_38.21.9`
  - `fullVer` field used by Updater: `PD2150CF_EX_A_38.21.9`
  - `version` field: `PD2150F_EX_IN_PD2150F_EXMA_38.21.9`
- IMEI not readable via adb (service returns error) — using placeholder;
  open question: does the vivo server validate IMEI/SN, or just
  model/version/country? (Answered in Results: placeholder accepted.)

## OFFICIAL ENDPOINTS (extracted from the stock Updater APK — analysis only)

- India/global host: `https://sysupgrade-api.vivoglobal.com`
  Path: `vgc/v2/getVgcAndPatch.do?`
- Request: `POST` with encrypted `jvq_param=` (AES); response is AES-encrypted
  JSON
- Helper endpoints seen in app: `auth/getAuthForClient?`,
  `/pk/redirPost.do` (download redirect)
- Wrong host to use: `https://sysupgrade.vivo.com.cn` (China; returns
  `retcode 210` for this device)

## KNOWN-GOOD VGC REQUEST FIELDS (IN/EX region)

```
model=PD2150F_EX
s_n=<last 5 of serial>
dType=phone
version=PD2150F_EX_IN_PD2150F_EXMA_38.21.9
public_model=V2117
cy=IN
cu=N
vgcSwVer=1.0.0
vgcCu=NULL
hasVgc=1
fullVer=PD2150CF_EX_A_38.21.9
si=in
ne=in
ch=IN
hwVer=PD2150F_EXMA
swVer=38.21.9
language=en_US
protocalversion=1.0
countrycode=IN
isMan=1
isFull=0
```

## WORK DONE SO FAR (at handoff)

- Positive control: same endpoint/crypto format works for another vivo model
  (`PD2419`) and returns `retcode 0` with a full JSON + official download URL.
  So endpoint, AES keys, headers and format were confirmed correct.
- `retcode 210` = "no update" — returned by the China host for all attempts.
- The global host had not yet been tested with the exact fields above.
- Local scripts ready (WSL, `/home/loq/y75_diag/`): `ota_vgc_global.py`,
  `get_ota_links.py` — not yet run at handoff time.

## TASKS, IN ORDER

1. Run the global-host query with the exact fields above. Follow the
   `/pk/redirPost.do` redirect for the real download URL if `retcode 0`.
2. If `210`: try baselines `38.21.2` / `38.17.2` and country/scy variants. To
   confirm the exact region rules, inspect these classes in the Updater dex
   (read-only analysis): `Lp0/a.b`, `Lk2/a.g/h`, and
   `HttpUtils.getUpdateRequestParams` around the `jvq_param=` code.
3. Capture what the real app sends (read-only on device): `adb logcat` while
   pressing "check for updates" in Settings, and dump the Updater app's
   `shared_prefs`. Compare its request fields byte-for-byte with ours.
4. Read-only device checks:
   `adb shell ls /oem/etc/domains/`,
   `adb shell cat /oem/etc/domains/com.bbk.updater`
   (confirms the correct official host the app actually uses).
5. Fallback: the app's older `/api2` protocol (substitution + 6-bit encoder,
   response field `xd` decodes to `n` when no update) with the exact EX/India
   fields.
6. If all server routes fail: document precisely which field/value the server
   rejects and why, as the final answer.

## DELIVERABLE

The official package URL (with `sha256`/`fileSize` from server metadata), or a
precise diagnosis of why the official server will not serve this build to this
device. **Delivered: both** — full package URL/hashes plus the `retcode 210`
diagnosis.

## Results (completed)

The official full firmware OTA package for `PD2150F_EX_A_38.21.9` was retrieved
directly from vivo's official global update server
(`sysupgrade-api.vivoglobal.com`) plus three incremental delta packages.

### 1. Official full firmware package (`PD2150F_EX_A_38.21.9`)

Querying `/vgc/v2/getVgcAndPatch.do?` with `isFull=0` from the earlier Android
13 baseline `38.13.6` returns a **full** block-based OTA ZIP
(`package-type=full`, `ota-type=BLOCK`) for `38.21.9`, resolved via
`/pk/redirPost.do`:

| Field | Value |
| :--- | :--- |
| Direct CDN URL | `https://in-sysup-ltdl.vivoglobal.com/upgrade/upload/UpdateFiles/20260902180439c9ac2d76eb9e3f83706375fe2d4078a0.zip` |
| Server `pkName` | `40706aa646339d024c816e66880c2c4e.zip` |
| `pkLen` / `Content-Length` | `4888240015` bytes (~4.55 GiB) |
| `pkSha256` | `2ff7a29574d738e1842fdef196d8c5462d1c51e5bd1d4af4992986e4e4965f93` |
| `pkMd5` / CDN `ETag` | `bb52c31211736bb8487fab3d8d4f3102` |
| Target OS / version | Funtouch OS 13 Global (`ardVer: "13"`, `version: "38.21.9"`) |
| HTTPS check | `HEAD` with standard TLS verification → `HTTP 200`, `Content-Type: application/zip`, `Content-Length: 4888240015` |

Verified ZIP contents via HTTP `Range` read of the Central Directory and
metadata files:

```
META-INF/com/android/metadata:
  package-type=full
  ota-type=BLOCK
  post-version=PD2150F_EX_A_38.21.9
  hardware-device=PD2150F_EXMA
  pre-device=2116
  post-build=vivo/2116/2116:13/TP1A.220624.014/compiler09011945:user/release-keys
  post-security_patch=2024-11-01
  ota-control=ro.vivo.system.region.version,none,W30|ro.vgc.cust.name,none,NULL,V000|
type.txt: 1
```

Contains full unpatched partition images: `boot.img`, `recovery.img`,
`dtbo.img`, `vbmeta*.img`, `lk.img`, `tee.img`, `scp.img`, `md1img.img`,
`preloader_*.img`, `firmware.bin`, `scatter.txt`,
`system.new.dat`..`15` (empty `system.patch.dat`),
`vendor.new.dat`..`15` (empty `vendor.patch.dat`),
`product.new.dat.br` (empty `product.patch.dat`), `vgc/*.new.dat.br`,
`oem/*.new.dat.br`, `dyn/*.new.dat.br`.

### 2. Incremental patch packages (`isFull=0`)

| Baseline `swVer` | Size (`pkLen`) | SHA-256 (`pkSha256`) | MD5 (`pkMd5`) | Direct CDN URL |
| :--- | :--- | :--- | :--- | :--- |
| `38.21.2` | `132327578` | `f79c74f6ec50de44e4dacd4fc71179e6a4effe6ae36d7d1b55d1fa8506572ae9` | `c142a89c4b14f2f0e5efbee2342850b7` | `https://in-sysup-ltdl.vivoglobal.com/upgrade/upload/UpdateFiles/2026090218223071d25df142f1a859a12222c538d5c1ac.zip` |
| `38.19.5` | `562395483` | `5246a0eec4acd57040e74c6d38991a2e6b83ff8ded383b141502c9bac07fb43f` | `b7141ab7c7d9278f4023819466439079` | `https://in-sysup-ltdl.vivoglobal.com/upgrade/upload/UpdateFiles/2026090218191729442477394046bf793c902d02088595.zip` |
| `38.17.2` | `839568071` | `dbca5cbf0d5e93ec2915f41cd3ecb8a7e09e964486c3d5db5c239a7df6ffb21d` | `5ab27d22e605fb7210b3539f9e39e6cb` | `https://in-sysup-akdl.vivoglobal.com/upgrade/upload/UpdateFiles/2026090218114383ccc9edf0111b09e520fc3737d2f758.zip` |

### 3. Protocol and `retcode 210` diagnosis

- Device host confirmation (`/oem/etc/domains/com.bbk.updater` via `adb`):
  `Updater_ServerAddressEx_key` = `sysupgrade-api.vivoglobal.com`,
  `Updater_DataCollectionEx_key` = `st-sysupgrade.vivoglobal.com`.
  Device props: `ro.vivo.product.model=PD2150F_EX`,
  `ro.vivo.oem.model=PD2150CF_EX`,
  `ro.vivo.product.version=PD2150CF_EX_A_38.21.9`,
  `ro.product.country.region=IN`, `ro.vgc.cust.name=NULL`,
  `ro.vgc.cust.version=1.0.0`,
  `persist.vivo.product.lastversion=PD2150CF_EX_A_38.21.2`.
- Why `38.21.9` and `isFull=1` returned `210` ("无更新"):
  - `38.21.9` is already the current latest release on the server, so
    querying `swVer=38.21.9` returns `210`.
  - All tested `isFull=1` queries (`38.21.9`, `38.21.2`, `38.19.5`,
    `38.17.2`, `38.13.6`, `6.18.0`, `6.16.2`, `1.13.8`, including variants
    with SHA-256 `imei`, `emmcid`, `isstlifeover=false`, `checkTrige=manual`,
    `disDownable=1`, `scy=IN`) returned `retcode 210`. In `com.bbk.updater`
    (`Lc0/a;.g` → `HttpUtils.getUpdateRequestParams`), `isFull` is set from
    `CommonUtils.isSystemBroken(ctx)` (recovery/broken-system check), and the
    global server does not publish an `isFull=1` entry for `PD2150F_EX` on
    this endpoint — instead, `isFull=0` from an older Android 13 baseline
    (`38.13.6`) serves the full `4.89 GB` `package-type=full` ZIP.
  - Older Android 11/12 builds (`1.13.8`, `6.16.2`, `6.18.0`) returned `210`
    under Android 13 `vgc/v2` parameters; changing `cu=IN` or
    `model=PD2150CF_EX` also returned `210` (server keys on
    `model=PD2150F_EX`, `cu=N`, `cy=IN`).
- **IMEI/SN validation:** server accepted placeholder `imei`
  (`861234567890123`) and `s_n=000CX` when `swVer` matched a valid upgrade
  path (`38.13.6`, `38.17.2`, `38.19.5`, `38.21.2`).
- **Device `shared_prefs` / `logcat` & `/api2`:**
  `/data/user/0/com.bbk.updater/shared_prefs/` returned `Permission denied`
  over non-root `adb`, and `logcat -d` contained no `Updater`/`EnStr`/`getVgc`
  entries after launching `com.bbk.updater/.ui.UpdateActivity`. Inspection of
  the dex dumps (`http_full.txt`, `base_full.txt`, `dex_search_out.txt`)
  confirmed `com.bbk.updater` `v3.1.6.8_eu` uses
  `vgc/v2/getVgcAndPatch.do?` (no `/api2` endpoint in this APK).

This package is the authoritative source for
[DEVICE_AND_TARGET.md](DEVICE_AND_TARGET.md) kernel/platform configuration.
No flashing was performed; the ZIP was inspected via HTTP `Range` reads only.
