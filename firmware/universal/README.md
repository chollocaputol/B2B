# Universal vessel firmware

The same firmware source supports enrolled T-Beam Supreme vessels. PlatformIO builds for an ESP32-S3 board with the existing 8 MB flash layout.

## Build profiles

| Profile | Purpose |
| --- | --- |
| `tbeam-supreme-offline` | Normal vessel operation and SD recording without hosted synchronization |
| `tbeam-supreme-cloud` | Normal vessel operation plus authenticated shore synchronization |
| `tbeam-supreme-enrollment` | Dedicated, supervised USB identity provisioning; not the normal operating image |

From the repository root, with PlatformIO installed:

```sh
pio run -d firmware/universal -e tbeam-supreme-offline
pio run -d firmware/universal -e tbeam-supreme-cloud
pio run -d firmware/universal -e tbeam-supreme-enrollment
```

These are build commands only. Select and verify an individual board and its existing identity before any authorized upload. Never erase flash or re-enroll a working board merely to update its firmware.

## Cloud configuration

Copy `include/study_sf_cloud_config.example.h` to `include/study_sf_cloud_config.generated.h` in a private build checkout. Set the node number to the enrolled identity, supply the intended Wi-Fi network and that device's own authorized login and Supabase publishable key. The generated header is private and ignored. The existing hosted endpoint is defined in `src/synchronization/dtn_worker.inc`; a different hosted project would require an explicit configuration review.

The example itself is deliberately unusable. Missing or mismatched configuration leaves storage available but cloud synchronization unavailable. Never include a service-role or secret key, actual device login or private compiled image in the repository.

## Source layout

| Path | Responsibility |
| --- | --- |
| `src/main.cpp` | Arduino setup and main loop |
| `src/runtime/` | Shared runtime state and declarations |
| `src/communication/` | LoRa and peer communication |
| `src/weather/` | Weather acquisition and processing |
| `src/display/` | OLED navigation and rendering |
| `src/hardware/` | Initialization, I2C and GNSS services |
| `src/storage/` | Record capture and SD filesystem backend |
| `src/synchronization/` | DTN worker and cloud upload |
| `include/` | Firmware interfaces and policies |
| `../shared/` | Shared communication, hardware and storage contracts |

The `.inc` implementation fragments are intentionally included into their owning translation unit, preserving existing initialization order and shared state.

## Operation

The normal boot recording mode is SOS_ARMED. CONTINUOUS enables routine observations. The OLED provides operational pages and development controls; simulated weather or shore states do not establish actual environmental or geographic measurements. Physical relay and unassigned indicator outputs remain disabled in these release profiles.

Use battery-only operation or USB-only with the battery removed when safe; the unresolved simultaneous battery/USB thermal issue remains outside this release. Power down before changing hardware or storage. Stop if abnormal heating occurs.

## Research recording and USB extraction

The default boot mode remains `SOS_ARMED`. On OLED Development page 8 (SD Recording), open the storage menu and select Recording Mode > `CONTINUOUS` for a research trial. Enable it again after reboot when another trial is intended. The existing DTN queue, cloud wire format and acknowledged file reclamation remain separate from research CSV recording.

| Local SD path | Contents |
| --- | --- |
| `/sd/telemetry/vNNNN/NN.csv` | Routine TX results and decoded peer RX, sequence, origin, flags, hop count, RSSI/SNR and coordinates when available |
| `/sd/weather/vNNNN/NN.csv` | Battery samples (30 s), micro observations (1 min) and macro observations (10 min), subject to existing scheduling and validity |
| `/sd/study_sf/vNNNN/<boot-uuid>.jsonl` | Existing DTN observations, subject to existing synchronization and reclamation |

`vNNNN` denotes the enrolled node (for example `v0002`). A recording boot allocates one number from the highest retained numbered CSV across both research directories plus one. Numbers begin at 01, extend beyond 99 and are shared by the two streams for that boot; files are created only when their first row is written. A counterpart may be absent. Existing UUID-named CSVs remain readable. Preserve the designated SD card and original files: deleting the highest retained numbers or replacing the card can permit number reuse. Numbers are not timestamps. Each row retains a boot UUID, uptime, record number and GNSS UTC when available. Missing data remain blank; a reused macro reading is not an independent micro measurement.

Before ending a supervised trial, return to `SOS_ARMED` and observe `[RESEARCH]` status until pending rows are drained (`pending_total=0`). Record both streams' attempted/written/lost/fault counters and trial boundaries. Investigate any nonzero loss or fault; counters alone do not prove no terminal loss or sudden-power-cut durability. Preserve raw files and independent trial evidence. Power down before changing power connections or SD cards. Do not interrupt an ongoing recording merely to extract data.

For extraction, use export-enabled firmware on V002 or V003, battery removed while powered off, USB-only with antenna attached, normal boot, `SOS_ARMED`, actual shore gate blocked, no active SOS, drained queues and serial monitor closed. Do not simulate shore admission or bypass a BUSY/ERROR response. From the repository root on Windows (substitute the verified COM port and node):

```powershell
python -m pip install pyserial
python scripts/THESIS_SD_Extract.py --port COM13 --node 2
# V003 example, only if COM10 is verified:
python scripts/THESIS_SD_Extract.py --port COM10 --node 3
```

Choose telemetry or weather/battery, then one listed recording or all listed recordings. Highest retained numbered file is listed first; legacy UUID order is not chronological. The utility reads each selected file twice, checks chunk CRC32 and SHA-256, and validates CSV node/boot identity. Exact original CSV bytes, incremental `EXPORT_MANIFEST.json` and USB diagnostics are saved in a new Downloads directory. On a failure, retain partial files and diagnostics; do not blindly retry or delete SD files. The utility does not export DTN JSONL, change SD files or support V001 in this revision.

The final numbered firmware has historical build/flash and direct recording evidence for V002/V003. Complete recording-loss accounting, final DTN coexistence, weather-reference accuracy and operational endurance remain unverified. The export command checks SOS at admission, but the worker does not independently recheck SOS immediately before the SD read; keep extraction supervised and stop if an emergency occurs. Battery percentage is not an independent current or power measurement. Research CSVs and private device artifacts must remain outside Git.

See [DTN operation](DTN_STORE_AND_FORWARD.md) and [enrollment and recovery](FLEET_ONBOARDING_AND_RECOVERY.md).
