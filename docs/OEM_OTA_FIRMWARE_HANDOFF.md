# Official OTA firmware retrieval — vivo Y75 V2117 (PD2150F_EX)

> **Device:** vivo Y75 4G (`V2117` / `PD2150F_EX`), user-owned, India retail unit.<br>
> **Scope:** Read-only analysis only. No flashing, no bootloader unlock, no device modification.<br>
> **Outcome:** Official full-block OTA package for `PD2150F_EX_A_38.21.9` obtained directly from vivo's global update server, plus three incremental delta packages.

## Overview

The device runs `PD2150F_EX_A_38.21.9`, but no public mirror hosts a package for this exact build (mirrors top out at `38.21.2`). This document records how the official full OTA ZIP was retrieved from vivo's own software-update servers — the same channel the stock Updater app (`com.bbk.updater`, `v3.1.6.8_eu`) uses on the device — purely via read-only protocol analysis, then used as the authoritative source for kernel/platform configuration in this root-kit project.

No flashing was performed. The ZIP was inspected through HTTP `Range` reads of its Central Directory only.

## Device facts (read-only via `adb`)

| Field | Value |
| :--- | :--- |
| Public model | `V2117` (`ro.vivo.product.model` = `PD2150F_EX`) |
| OEM model | `PD2150CF_EX` |
| Hardware version | `PD2150F_EXMA` |
| Region / language | `IN` / `en_US` |
| Updater build field | `PD2150F_EX_IN_PD2150F_EXMA_38.21.9` |
| FullVer used by Updater | `PD2150CF_EX_A_38.21.9` |
| Current software version | `38.21.9` |
| OS | Funtouch OS 13 Global (`ardVer: "13"`, Android `13`) |
| Security patch | `2024-11-01` |

Serial/IMEI are intentionally not published.

## Endpoints (extracted from the stock Updater APK, analysis only)

| Endpoint | Purpose |
| :--- | :--- |
| `https://sysupgrade-api.vivoglobal.com/vgc/v2/getVgcAndPatch.do?` | Main update query (global) |
| `https://sysupgrade-api.vivoglobal.com/pk/redirPost.do` | Download redirect / real CDN URL |
| `https://sysupgrade.vivo.com.cn/...` | China host — returns `retcode 210` for this device (wrong region) |

The request is `POST` with an AES-encrypted `jvq_param=` body; the response is AES-encrypted JSON.

## Retrieval method

1. Query the global host `/vgc/v2/getVgcAndPatch.do?` with `isFull=0` from an older Android 13 baseline (`38.13.6`) as `swVer`.
2. The server resolves the latest full `package-type=full` block OTA for `38.21.9`.
3. Follow `/pk/redirPost.do` to obtain the direct CDN download URL.
4. Verify the ZIP via HTTP `HEAD`/`Range`: `HTTP 200`, `application/zip`, matching `Content-Length` and SHA-256.
5. Inspect contents via Central Directory `Range` reads (no download required).

### Known-good request fields (IN/EX region)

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

Device props confirming the official host (`/oem/etc/domains/com.bbk.updater`):

- `Updater_ServerAddressEx_key` = `sysupgrade-api.vivoglobal.com`
- `Updater_DataCollectionEx_key` = `st-sysupgrade.vivoglobal.com`

## Results

### 1. Full firmware package (`PD2150F_EX_A_38.21.9`)

| Field | Value |
| :--- | :--- |
| Direct CDN URL | `https://in-sysup-ltdl.vivoglobal.com/upgrade/upload/UpdateFiles/20260902180439c9ac2d76eb9e3f83706375fe2d4078a0.zip` |
| Server `pkName` | `40706aa646339d024c816e66880c2c4e.zip` |
| Size (`pkLen`) | `4,888,240,015` bytes (~4.55 GiB) |
| SHA-256 (`pkSha256`) | `2ff7a29574d738e1842fdef196d8c5462d1c51e5bd1d4af4992986e4e4965f93` |
| MD5 (`pkMd5`) / CDN ETag | `bb52c31211736bb8487fab3d8d4f3102` |
| package-type / ota-type | `full` / `BLOCK` |
| post-version / hardware-device | `PD2150F_EX_A_38.21.9` / `PD2150F_EXMA` |
| post-build | `vivo/2116/2116:13/TP1A.220624.014/compiler09011945:user/release-keys` |

**ZIP contents (Central Directory):** `boot.img`, `recovery.img`, `dtbo.img`, `vbmeta*.img`, `lk.img`, `tee.img`, `scp.img`, `md1img.img`, `preloader_*.img`, `firmware.bin`, `scatter.txt`, `system.new.dat` (0–15, empty `system.patch.dat`), `vendor.new.dat` (0–15, empty `vendor.patch.dat`), `product.new.dat.br` (empty `product.patch.dat`), `vgc/*.new.dat.br`, `oem/*.new.dat.br`, `dyn/*.new.dat.br`.

### 2. Incremental patch packages

| Baseline `swVer` | Size | SHA-256 | MD5 | Direct CDN URL |
| :--- | :--- | :--- | :--- | :--- |
| `38.21.2` | `132,327,578` | `f79c74f6ec50de44e4dacd4fc71179e6a4effe6ae36d7d1b55d1fa8506572ae9` | `c142a89c4b14f2f0e5efbee2342850b7` | `https://in-sysup-ltdl.vivoglobal.com/upgrade/upload/UpdateFiles/2026090218223071d25df142f1a859a12222c538d5c1ac.zip` |
| `38.19.5` | `562,395,483` | `5246a0eec4acd57040e74c6d38991a2e6b83ff8ded383b141502c9bac07fb43f` | `b7141ab7c7d9278f4023819466439079` | `https://in-sysup-ltdl.vivoglobal.com/upgrade/upload/UpdateFiles/2026090218191729442477394046bf793c902d02088595.zip` |
| `38.17.2` | `839,568,071` | `dbca5cbf0d5e93ec2915f41cd3ecb8a7e09e964486c3d5db5c239a7df6ffb21d` | `5ab27d22e605fb7210b3539f9e39e6cb` | `https://in-sysup-akdl.vivoglobal.com/upgrade/upload/UpdateFiles/2026090218114383ccc9edf0111b09e520fc3737d2f758.zip` |

### 3. `retcode 210` diagnosis

`38.21.9` is already the latest release on the server, so querying `swVer=38.21.9` returns `retcode 210` ("no update"). All `isFull=1` queries returned `210` — the global server does not publish an `isFull=1` entry for `PD2150F_EX` on this endpoint. Instead, `isFull=0` from an older Android 13 baseline (`38.13.6`) serves the full `~4.55 GiB` `package-type=full` ZIP.

Server accepted placeholder IMEI/SN (`861234567890123`, `s_n=000CX`) when `swVer` matched a valid upgrade path. `com.bbk.updater` `v3.1.6.8_eu` uses `vgc/v2/getVgcAndPatch.do?` (no `/api2` endpoint in this APK version).

## Capabilities — what this package enables

- **Kernel/platform verification:** `vmlinux` + `offsets` extracted from the official `boot.img` for exact-build configuration matching (`targets/y75_389/`).
- **Build provenance:** every artifact in this repo (`payload`, `dist/*.zip`) is tied to the exact official build SHA-256 above.
- **Delta recovery:** three incremental packages available to reconstruct intermediate builds read-only.

## References

- Device/target configuration: [`DEVICE_AND_TARGET.md`](DEVICE_AND_TARGET.md)
- Stable checkpoint: [`STABLE_CHECKPOINT_20261225.md`](STABLE_CHECKPOINT_20261225.md)
- Reproducible build: [`tools/build.sh`](../../tools/build.sh)
- Hash verification: [`tools/verify_hashes.sh`](../../tools/verify_hashes.sh)

## License

Apache-2.0 ([LICENSE](../../LICENSE)); AI-assisted adaptation noted in [`NOTICE`](../../NOTICE).

</content>