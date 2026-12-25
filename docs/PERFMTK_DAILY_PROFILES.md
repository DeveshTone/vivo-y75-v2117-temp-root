# PerfMTK daily + focused-gaming pairing (read-only research)

PerfMTK v17.3 (`com.juaniman.perfmtkmanager`, module `/data/adb/modules/perfmtk`)
is started once from Termux root after each boot:
`su -c '/data/local/tmp/perfmtk/perfmtkd'` (daemon self-isolated to the little
cluster, LMK shield `oom_score_adj=-1000`). It registers 9 drivers — CPU/EAS,
GPU/GED, FPSGO, Sensor/Gyro, Linux VM & Memory, I/O & Block, Game Boost Engine,
Smart Charge & Thermal, Display & Refresh Rate — and listens on the abstract
socket `@perfmtkd_ctrl`.

## Why the Manager works without `su`

Manager source (`lib/core/native_ipc_channel.dart`,
`lib/core/platform/daemon_gateway.dart`, `lib/features/system/data/system_repository.dart`):
`setProfile()` sends `APPLY <profile>` directly over Android LocalSocket to
`@perfmtkd_ctrl` (zero `su` forks). `RootShellManager` (`Process.start('su', [])`)
is only the fallback when IPC fails, and is needed to start/reconfigure the
daemon or edit config files. Since `perfmtkd` is already root, the app can
switch among the four cached profiles without `su`.

## Safety sanitization already applied

- `rootkit/dev_fix_app_profiles.sh` / `scripts/perfmtk_appprofiles_install.sh`
  stripped `;thermal=off` and `;charge_bypass=on` from `app_profiles.conf`.
- `scripts/perfmtk_trial3.sh` neutralized `DISABLE_THERMAL_SERVICES=false`,
  `UNLOCK_FPS_THERMAL=false`, `BYPASS_CHARGE_THROTTLE=false` in the profile
  `.conf` files.
- `perfmtk -s` live: `CHARGE_BYPASS=Standard`, `BATTERY_CARE=Disabled`,
  `ppm is enabled`, SoC ~37–38.5 °C / battery ~31 °C at idle.
- `app_profiles.conf`: `DEFAULT_PROFILE=balanced`,
  `SCREEN_OFF_PROFILE=powersave+`, `APP_DEBOUNCE_MS=2000`, 15 app rules (games
  → `performance;gbe=1;render_boost=1;fps=120;touch=game`; video/social →
  `powersave`).

## Verified effective `balanced` values

Live sysfs matched `balanced.conf` exactly: `schedutil`, `cpu0`
max/min `2000000`/`500000`, `cpu6` `2050000`/`774000`,
`swappiness=60`, `vfs_cache_pressure=80`, `watermark_scale_factor=45`.

## Profile comparison (values from `config/profiles/*.conf`)

| Setting | balanced | performance | powersave | powersave+ |
| :--- | :--- | :--- | :--- | :--- |
| `MAX_FREQS` (kHz, c0/c6) | 2000000 / 2050000 | 2000000 / 2050000 | 1500000 / 1530000 | 1275000 / 1002000 |
| `MIN_FREQS` | 500000 / 774000 | 774000 / 774000 | 500000 / 774000 | 500000 / 774000 |
| `CORE_CONFIG` | `cpu0:6:6\|cpu6:2:1` | `cpu0:6:6\|cpu6:2:2` | `cpu0:6:6\|cpu6:2:0` | `cpu0:6:6\|cpu6:2:0` |
| `UP/DOWN_RATE_LIMIT_US` | 500/500, 10000/15000 | 500/500, 10000/16000 | 10000/10000, 500/500 | 50000/50000, 100/100 |
| `CPU_DMA_LATENCY_US` / `TASK_TURBO_FEATS` | -1 / 0 | 100 / 15 | -1 / 0 | -1 / 0 |
| `UCLAMP_MIN/MAX_TOP_APP` | 15 / 100 | 12 / 100 | 0 / 60 | 0 / 50 |
| `DVF_GOVERNOR` | simple_ondemand | simple_ondemand | powersave | powersave |
| `GED` boost / margin | off / 130 | smart+boost on, level 60, margin 40 | off | off |
| `FPSGO` `FORCE_ONOFF` / quantile | 2 / 50 | 1 / 95, BLC_BOOST=3, BOOST_VIP=1 | 0 | 0 |
| `GBE_ENABLE` | 0 | 1 (3500/4500 mA avg/max) | 0 | 0 |
| `BATTERY_TEMP_LIMIT` | 52 | 52 | 48 | 45 |
| `REFRESH_RATE` | 0 (system) | 60 | 60 | 0 (system) |
| VM `SWAPPINESS` / `WMF` / `MGLRU_MIN_TTL` / `COMPACT` / `VFS` | 60 / 45 / 500 / 10 / 80 | 5 / 20 / 2000 / 0 / 50 | 100 / 50 / 0 / 0 / 100 | 120 / 50 / 0 / 0 / 100 |
| `GAME_MODE` / `SENSOR_BOOST` / touch thresholds | false / false / 35,25 | true / true / 0,0 | false / false / 35,25 | false / false / 35,25 |

All four keep `GOVERNOR="schedutil schedutil"`, `GPU_FREQ=0`,
`GPU_GOVERNOR="none"`, and thermal/charge bypass flags `false`.

## Kernel-4.14 no-ops

`UCLAMP_TOP_APP=Not supported`, `up_rate_limit_us`/`down_rate_limit_us` and
`compaction_proactiveness` sysfs absent, `POWERHOOK=Unwrapped` (Android 13 vs
14+ AIDL PowerHAL), `proc_connector` unsupported, `DRAM_FREQ=N/A`, panel capped
at 60 Hz. Those entries are harmless but do not apply on this kernel.

## Comparison: Encore Tweaks (researched, not installed)

Encore (Rem01Gaming) is a Magisk/KernelSU/APatch boot module with `encored`,
`encore_profiler`, `gamelist.json`, `device_mitigation.json` and a WebUI. It
detects games via `IProcessObserver` and applies `perfcommon`, `balance`,
`performance`, `performance_lite`, `powersave`:

| Area | PerfMTK (this setup) | Encore Tweaks |
| :--- | :--- | :--- |
| CPU governor | `schedutil` | Forces `performance` (unless `NO_PERFORMANCE_CPUGOV` or lite) |
| CPU clocks | Fixed max/min caps | Pins `scaling_min/max_freq` to `cpuinfo_max_freq`; PPM `hard_userlimit_{max,min}_cpu_freq`; toggles `/proc/ppm/enabled` |
| Thermal / PPM | Bypass flags false, `ppm is enabled` | Clears `PWR_THRO\|THERMAL` in `/proc/ppm/policy_status`, `ignore_thermal_protect`, `gpufreq_power_limited` |
| GPU | GED boost/margin, FPSGO, GBE | Forces `/proc/gpufreq/gpufreq_opp_freq`, `gpufreqv2/fix_target_opp_index`, GPU max/min/floor/cap clocks, devfreq unlock |
| DDR / DRAM | No DDR override | `/sys/class/devfreq/*devfreq_mif*`, `*memlat*`, `*latfloor*`, `mtk-dvfsrc-devfreq`, `dvfsrc_req_ddr_opp` |
| Scheduler | EAS, `task_turbo`, DMA latency | `/dev/stune/top-app/schedtune.{boost,prefer_idle}`, `sched_features` |
| Root integration | Daemon started once via Termux root; Manager uses IPC | Requires Magisk/KernelSU/APatch boot module |

**Recommendation for this RAM-only root:** keep PerfMTK `balanced` for daily
use, `performance` (or the game auto-switch) for 1–2 h focused gaming, watch
SoC/battery temperature (drop back to `balanced` if sustained >45–48 °C), and
do not install Encore — it removes the thermal/PPM/DDR/GPU guardrails and
requires a second kernel patch set on top of the exploit. See the companion
research repo's `research/PERFMTK_KSU_DEEP.md` warning about Helio G96 heat.
