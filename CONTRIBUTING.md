# Contributing

This repository documents an authorized-device, RAM-only temporary root for the
vivo Y75 V2117. Contributions are welcome for documentation, verification logs,
defensive analysis and cleaner scripts, subject to:

1. **Authorized hardware only.** No instructions for devices you do not own or
   are not permitted to test.
2. **No persistence or flashing.** Do not propose boot/system/vendor writes,
   bootloader unlocks, OTA tampering or KernelSU/LKM persistence on this
   checkpoint.
3. **Keep builds reproducible.** Any change to `src/` must rebuild
   `payload/y75_full` via `tools/build.sh`, refresh
   `checkpoints/20261225_STABLE/MANIFEST.txt`, and update the pinned hash in
   `README.md`, `NOTICE` and the relevant checkpoint doc.
4. **Safety first.** Do not re-enable `;thermal=off`, `;charge_bypass=on`,
   `DISABLE_THERMAL_SERVICES=1` or `UNLOCK_FPS_THERMAL=true` in paired configs;
   do not kill `y75_full permmap` or `y75_full credswap` processes during a
   live root session.
5. **Evidence over claims.** Include boot_id, hashes, `/proc` or `dmesg`
   evidence, and state what was not verified.

See [docs/STABILITY_RESEARCH.md](docs/STABILITY_RESEARCH.md) for the local
stability rules this checkpoint follows.
