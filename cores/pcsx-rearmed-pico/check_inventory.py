#!/usr/bin/env python3
"""Require the real CPU/loader exports and report every remaining provider."""
import json
from pathlib import Path
import re
import sys

out = Path(sys.argv[1])
imports = sorted({line.split()[-1] for line in (out / "imports.txt").read_text().splitlines() if line.strip()})
if {"getc", "getchar", "stdin", "printf", "fopen", "fread", "fwrite", "fclose", "strtok", "BiosBootBypass", "MiscShutdown"}.intersection(imports):
    raise SystemExit("Desktop lifecycle/terminal/file providers leaked into the native machine")
exports = {line.split()[-1] for line in (out / "exports.txt").read_text().splitlines() if line.strip()}
required = {"pcsx_pico_cpu_section_check", "pcsx_pico_cpu_snapshot_bytes", "pcsx_pico_cpu_snapshot_check", "pcsx_pico_cpu_capture",
            "pcsx_backend_cpu_bound", "pcsx_backend_cpu_restore", "pcsx_backend_cpu_overlaps",
            "pcsx_pico_cpu_restore", "pcsx_pico_cpu_overlaps", "pcsx_pico_memory_bound", "psxInit", "psxRegs", "psxInt", "psxMemInit", "psxMemRead32",
            "pcsx_pico_snapshot_scratch_bytes", "pcsx_pico_snapshot_capture", "pcsx_pico_snapshot_check",
            "pcsx_pico_snapshot_restore", "pcsx_pico_snapshot_overlaps",
            "psxReset", "psxShutdown", "pcsx_pico_machine_close", "pcsx_pico_runtime_legacy_stop",
            "pcsx_pico_gpu_snapshot_ready", "pcsx_pico_spu_snapshot_ready",
            "pcsx_pico_io_snapshot_context_check", "pcsx_pico_io_snapshot_bound",
            "pcsx_pico_cd_snapshot_compatible", "pcsx_backend_sio_state_hw_check",
            "pcsx_pico_cd_snapshot_context_check", "pcsx_backend_cd_state_context_check",
            "pcsx_pico_cache_capture", "pcsx_pico_cache_check", "pcsx_pico_cache_restore",
            "pcsx_backend_cache_capture", "pcsx_backend_cache_restore",
            "pcsx_pico_gpu_capture", "pcsx_pico_spu_capture", "pcsx_pico_bios_capture", "pcsx_backend_bios_capture",
            "pcsx_pico_bios_snapshot_bytes", "pcsx_pico_bios_snapshot_check", "pcsx_pico_bios_snapshot_restore",
            "pcsx_backend_bios_state_bytes", "pcsx_backend_bios_state_check", "pcsx_backend_bios_state_restore",
            "psxBios_strtok", "psxBiosCheckBranch",
            "pcsx_pico_mdec_snapshot_bytes", "pcsx_pico_mdec_snapshot_capture",
            "pcsx_pico_mdec_snapshot_check", "pcsx_pico_mdec_snapshot_restore",
            "pcsx_pico_mdec_snapshot_context_check", "pcsx_backend_mdec_state_context_check",
            "pcsx_backend_mdec_state_bytes", "pcsx_backend_mdec_capture",
            "pcsx_backend_mdec_state_check", "pcsx_backend_mdec_state_restore",
            "pcsx_pico_gpu_snapshot_bytes", "pcsx_pico_gpu_snapshot_capture", "pcsx_pico_gpu_snapshot_check", "pcsx_pico_gpu_snapshot_restore",
            "pcsx_pico_spu_snapshot_bytes", "pcsx_pico_spu_snapshot_scratch_bytes", "pcsx_pico_spu_snapshot_capture",
            "pcsx_pico_spu_snapshot_check", "pcsx_pico_spu_snapshot_restore", "pcsx_backend_SPUextra_bytes",
            "pcsx_backend_SPUcheck", "pcsx_backend_SPUxa_reset", "pcsx_backend_SPUxa_state", "pcsx_pico_state_scratch",
            "pcsx_pico_io_capture", "pcsx_pico_io_snapshot_bytes", "pcsx_pico_io_snapshot_check", "pcsx_pico_io_snapshot_restore", "pcsx_pico_io_overlaps",
            "pcsx_pico_io_snapshot_event_check", "pcsx_backend_sio_event_check",
            "pcsx_backend_sio_state_bytes", "pcsx_backend_sio_capture", "pcsx_backend_sio_state_check",
            "pcsx_backend_sio_state_compatible", "pcsx_backend_sio_state_restore", "pcsx_backend_sio_overlaps",
            "pcsx_backend_pad_state_bytes", "pcsx_backend_pad_capture", "pcsx_backend_pad_state_check",
            "pcsx_backend_pad_state_restore", "pcsx_backend_pad_overlaps", "pcsx_pico_cd_capture", "pcsx_pico_cd_busy",
            "pcsx_pico_cd_snapshot_bytes", "pcsx_pico_cd_snapshot_check", "pcsx_pico_cd_snapshot_restore", "pcsx_pico_cd_overlaps",
            "pcsx_backend_cd_state_bytes", "pcsx_backend_cd_capture", "pcsx_backend_cd_state_check",
            "pcsx_backend_cd_state_restore", "pcsx_backend_cd_overlaps",
            "pcsx_pico_timing_snapshot_bytes", "pcsx_pico_timing_snapshot_capture", "pcsx_pico_timing_snapshot_check",
            "pcsx_pico_timing_snapshot_restore", "pcsx_pico_timing_overlaps",
            "pcsx_backend_timer_state_bytes", "pcsx_backend_timer_capture", "pcsx_backend_timer_state_check",
            "pcsx_backend_timer_state_restore", "pcsx_backend_timer_overlaps",
            "SaveFuncs", "pcsx_pico_state_begin", "pcsx_pico_state_finish", "pcsx_pico_state_abort",
            "pcsx_pico_state_live", "pcsx_pico_runtime_busy",
            "Config", "EmuUpdate", "SysPrintf", "SysMessage", "pcsx_pico_runtime_open", "pcsx_pico_runtime_close",
            "pcsx_pico_runtime_live", "pcsx_pico_runtime_error",
            "psxMemReset", "psxMemShutdown", "psxMap", "psxUnmap", "pcsx_backend_mem_init", "pcsx_backend_mem_shutdown",
            "pcsx_backend_mem_reset", "pcsx_pico_memory_bytes", "pcsx_pico_memory_state", "pcsx_pico_memory_open",
            "pcsx_pico_memory_close", "pcsx_pico_memory_overlaps",
            "gteRTPS_sf1lm0", "pcsx_pico_load_exe", "ps1_exe_load", "ps1_exe_inspect",
            "psxHwRead32", "psxHwWrite32", "psxRcntInit", "psxRcntUpdate", "rcnts",
            "irq_test", "gen_interupt", "events_restore", "pcsx_pico_boot_exe",
            "pcsx_pico_timing_reset", "pcsx_pico_timing_restore",
            "pcsx_pico_spu_open", "pcsx_pico_spu_close", "pcsx_pico_spu_flush", "pcsx_pico_spu_bytes",
            "pcsx_backend_SPUinit", "pcsx_backend_SPUasync", "pcsx_backend_SPUwriteDMAMem",
            "pcsx_backend_SPUfreeze", "psxDma4", "psxDma6", "SPUirq", "spuUpdate", "SPU_async",
            "pcsx_pico_spu_state", "pcsx_pico_spu_overlaps",
            "pcsx_pico_gpu_bytes", "pcsx_pico_gpu_state", "pcsx_pico_gpu_overlaps",
            "pcsx_pico_gpu_open", "pcsx_pico_gpu_present", "pcsx_pico_gpu_close",
            "pcsx_backend_GPUinit", "pcsx_backend_GPUdmaChain", "pcsx_backend_GPUfreeze",
            "pcsx_backend_GPUvBlank", "renderer_do_cmd_list", "gpu_state_change", "GPU_vBlank",
            "pcsx_pico_bios_bytes", "pcsx_pico_bios_state", "pcsx_pico_bios_prepare",
            "pcsx_pico_bios_boot_state", "pcsx_pico_bios_close", "pcsx_pico_hle_uncompress",
            "psxBiosInit", "psxBiosShutdown", "psxBiosSetupBootState", "psxHLEt", "biosA0", "biosB0", "biosC0",
            "inflateInit_", "inflate", "inflateEnd", "zcalloc", "zcfree", "crc32", "pcsx_lk_crc32",
            "sioRead8", "sioWrite8", "sioWriteMode16", "sioWriteCtrl16", "sioInterrupt", "sioReset",
            "PAD1_startPoll", "PAD1_poll", "PAD2_startPoll", "PAD2_poll", "padReset",
            "Mcd1Data", "Mcd2Data", "McdDisable", "McdFlag", "SaveMcd", "LoadMcd", "LoadMcds", "CreateMcd",
            "pcsx_pico_io_open", "pcsx_pico_io_live", "pcsx_pico_pad_set", "pcsx_pico_card_dirty",
            "pcsx_pico_card_copy", "pcsx_pico_card_ack", "pcsx_pico_io_close", "ps1_card_sd_read", "ps1_card_sd_write",
            "mdecInit", "mdecRead0", "mdecRead1", "mdecWrite0", "mdecWrite1", "psxDma0", "psxDma1",
            "mdec0Interrupt", "mdec1Interrupt", "mdecFreeze",
            "cdrReset", "cdrInterrupt", "cdrPlayReadInterrupt", "cdrLidSeekInterrupt", "cdrDmaInterrupt",
            "cdrRead0", "cdrRead1", "cdrRead2", "cdrRead3", "cdrWrite0", "cdrWrite1", "cdrWrite2", "cdrWrite3",
            "cdrFreeze", "psxDma3", "cdra_getTN", "cdra_getTD", "cdra_getStatus", "cdra_readTrack",
            "cdra_readSub", "cdra_readCDDA", "cdra_prefetch", "cdra_getBuffer", "pcsx_pico_cd_open",
            "pcsx_pico_cd_live", "pcsx_pico_cd_close", "ps1_disc_open", "ps1_disc_read", "calcCrc",
            "SPU_playADPCMchannel", "SPU_playCDDAchannel", "SPU_setCDvol", "xa_decode_sector",
            "pcsx_backend_SPUplayADPCMchannel", "pcsx_backend_SPUplayCDDAchannel", "pcsx_backend_SPUsetCDvol",
            "ps1_iso_mount", "ps1_iso_find", "ps1_iso_read", "ps1_iso_load_boot", "pcsx_pico_cd_load_boot",
            "psxBiosCnfLoaded", "LoadCdromFile", "pcsx_pico_cd_guest_path",
            "CheckCdrom", "CdromId", "CdromLabel", "CdromFrontendId", "ps1_iso_boot_inspect", "ps1_iso_probe",
            "LoadCdromMainExe", "pcsx_pico_cd_boot_begin", "pcsx_pico_cd_boot_status", "pcsx_pico_cd_boot_error",
            "pcsx_pico_cd_boot_failed", "ps1_disc_open_slice", "ps1_cue_parse", "ps1_media_open", "ps1_media_probe",
            "pcsx_pico_cd_open_path", "ps1_disc_open_track", "ps1_disc_open_cooked", "ps1_media_open_toc", "ps1_media_read_cdda",
            "pcsx_pico_cd_pregap"}
if required - exports:
    raise SystemExit(f"Missing actual CPU/loader exports: {sorted(required - exports)}")
if any(name.startswith("pcsx_probe_") for name in exports):
    raise SystemExit("Test-only device providers leaked into the native object")
snapshot_imports = {line.split()[-1] for line in (out / "snapshot-imports.txt").read_text().splitlines()
                    if line.strip() and not line.endswith(":")}
if {"malloc", "calloc", "free", "fopen", "fread", "fwrite", "fclose", "gzopen", "pthread_create",
    "execI", "events_restore", "schedule_timeslice"}.intersection(snapshot_imports):
    raise SystemExit("Snapshot coordinator allocates, performs desktop I/O or executes/rebuilds guest events")
if not {"pcsx_pico_state_begin", "pcsx_pico_state_finish", "pcsx_pico_spu_capture", "pcsx_pico_gpu_snapshot_capture", "pcsx_pico_gpu_snapshot_check", "pcsx_pico_bios_capture",
        "pcsx_pico_spu_snapshot_capture", "pcsx_pico_spu_snapshot_check", "pcsx_pico_io_capture", "pcsx_pico_cd_capture",
        "pcsx_pico_cache_capture", "pcsx_pico_bios_snapshot_check",
        "pcsx_pico_mdec_snapshot_capture", "pcsx_pico_mdec_snapshot_context_check", "pcsx_pico_io_snapshot_event_check",
        "pcsx_pico_cd_snapshot_context_check", "pcsx_pico_timing_snapshot_check", "pcsx_pico_timing_snapshot_capture",
        "pcsx_pico_cpu_capture", "pcsx_pico_cpu_section_check", "crc32",
        "pcsx_pico_cpu_restore", "pcsx_backend_cpu_bound", "pcsx_pico_memory_bound",
        "pcsx_pico_gpu_snapshot_restore", "pcsx_pico_spu_snapshot_restore", "pcsx_pico_bios_snapshot_restore",
        "pcsx_pico_mdec_snapshot_restore", "pcsx_pico_io_snapshot_restore", "pcsx_pico_cd_snapshot_restore",
        "pcsx_pico_timing_snapshot_restore", "pcsx_pico_gpu_snapshot_ready", "pcsx_pico_spu_snapshot_ready",
        "pcsx_pico_io_snapshot_context_check", "pcsx_pico_io_snapshot_bound", "pcsx_pico_cd_snapshot_compatible",
        "pcsx_pico_machine_close"}.issubset(snapshot_imports):
    raise SystemExit("Coordinated snapshot lost real participant/transport/checksum bindings")
machine_imports = {line.split()[-1] for line in (out / "machine-imports.txt").read_text().splitlines() if line.strip()}
if {"malloc", "calloc", "free", "fopen", "fread", "fwrite", "pthread_create", "execI"}.intersection(machine_imports):
    raise SystemExit("Owned machine close allocates, accesses disk or executes the guest")
if not {"pcsx_pico_runtime_close", "pcsx_pico_cd_close", "pcsx_pico_io_close", "pcsx_pico_gpu_close",
        "pcsx_pico_spu_close", "pcsx_pico_bios_close", "pcsx_pico_memory_close", "pcsx_pico_memory_bound",
        "pcsx_pico_state_live", "pcsx_pico_card_dirty", "pcsx_pico_runtime_busy", "pcsx_pico_cd_busy"}.issubset(machine_imports):
    raise SystemExit("Owned machine close lost lifecycle/preflight/dirty-card participants")
cpu_imports = {line.split()[-1] for line in (out / "r3000a-imports.txt").read_text().splitlines() if line.strip()}
if not {"pcsx_pico_machine_close", "pcsx_pico_runtime_legacy_stop"}.issubset(cpu_imports):
    raise SystemExit("Native CPU lifecycle bypasses guarded close or fail-closed reset")
cpu_state_imports = {line.split()[-1] for line in (out / "cpu-state-imports.txt").read_text().splitlines()
                     if line.strip() and not line.endswith(":")}
if {"malloc", "calloc", "free", "fopen", "fread", "fwrite", "fclose", "pthread_create",
    "intApplyConfig", "execI", "events_restore", "schedule_timeslice"}.intersection(cpu_state_imports):
    raise SystemExit("CPU wrapper bypasses checked native rebind, executes guest code or allocates")
if not {"pcsx_backend_cpu_bound", "pcsx_backend_cpu_restore", "pcsx_backend_cpu_overlaps", "SaveFuncs",
        "pcsx_pico_state_begin", "pcsx_pico_state_abort", "pcsx_pico_cache_check",
        "pcsx_pico_state_live", "pcsx_pico_memory_bound",
        "pcsx_pico_runtime_busy", "pcsx_pico_cd_busy", "psxRegs", "Config", "frame_counter"}.issubset(cpu_state_imports):
    raise SystemExit("CPU state lost native bindings, real prefix or lifecycle admission")
gpu_state_imports = {line.split()[-1] for line in (out / "gpu-state-imports.txt").read_text().splitlines()
                     if line.strip() and not line.endswith(":")}
if {"malloc", "calloc", "free", "fopen", "fread", "fwrite", "fclose", "pthread_create"}.intersection(gpu_state_imports):
    raise SystemExit("GPU state bypasses bounded caller-owned storage")
if not {"pcsx_backend_GPUfreeze", "pcsx_pico_state_begin", "pcsx_pico_state_abort", "SaveFuncs",
        "pcsx_pico_memory_state", "pcsx_pico_runtime_busy", "pcsx_pico_cd_busy"}.issubset(gpu_state_imports):
    raise SystemExit("Actual GPU snapshot lost native freeze, transport or callback admission")
spu_state_imports = {line.split()[-1] for line in (out / "spu-state-imports.txt").read_text().splitlines()
                     if line.strip() and not line.endswith(":")}
if {"malloc", "calloc", "free", "fopen", "fread", "fwrite", "fclose", "pthread_create"}.intersection(spu_state_imports):
    raise SystemExit("SPU state bypasses bounded caller-owned storage")
if not {"pcsx_backend_SPUfreeze", "pcsx_backend_SPUcheck", "pcsx_backend_SPUextra_bytes", "pcsx_backend_SPUxa_reset", "pcsx_backend_SPUxa_state",
        "pcsx_pico_state_begin", "pcsx_pico_state_abort", "pcsx_pico_state_scratch", "SaveFuncs",
        "pcsx_pico_runtime_busy", "pcsx_pico_cd_busy"}.issubset(spu_state_imports):
    raise SystemExit("Actual SPU state lost typed private fields, owned scratch or lifecycle bindings")
bios_state_imports = {line.split()[-1] for line in (out / "bios-state-imports.txt").read_text().splitlines()
                      if line.strip() and not line.endswith(":")}
if {"malloc", "calloc", "free", "fopen", "fread", "fwrite", "fclose", "pthread_create"}.intersection(bios_state_imports):
    raise SystemExit("HLE state bypasses bounded caller-owned storage")
if not {"pcsx_backend_bios_capture", "pcsx_backend_bios_state_bytes", "pcsx_backend_bios_state_check",
        "pcsx_backend_bios_state_restore", "pcsx_pico_state_begin", "pcsx_pico_state_abort",
        "pcsx_pico_memory_state", "pcsx_pico_runtime_busy", "pcsx_pico_cd_busy"}.issubset(bios_state_imports):
    raise SystemExit("Actual HLE state lost typed metadata, transport admission or lifecycle bindings")
cache_imports = {line.split()[-1] for line in (out / "cache-imports.txt").read_text().splitlines()
                 if line.strip() and not line.endswith(":")}
if {"malloc", "calloc", "free", "fopen", "fread", "fwrite", "fclose", "pthread_create"}.intersection(cache_imports):
    raise SystemExit("Interpreter cache bypasses caller-owned storage")
if not {"pcsx_backend_cache_capture", "pcsx_backend_cache_restore", "pcsx_pico_state_begin", "pcsx_pico_state_abort",
        "pcsx_pico_memory_state", "pcsx_pico_runtime_busy", "pcsx_pico_cd_busy"}.issubset(cache_imports):
    raise SystemExit("Actual interpreter cache lost ownership or native backend bindings")
if "SaveFuncs" in imports:
    raise SystemExit("Native bounded SaveFuncs remains unresolved")
state_imports = {line.split()[-1] for line in (out / "state-imports.txt").read_text().splitlines()
                 if line.strip() and not line.endswith(":")}
if {"malloc", "calloc", "free", "fopen", "fread", "fwrite", "fclose", "gzopen", "gzread", "gzwrite", "pthread_create"}.intersection(state_imports):
    raise SystemExit("State transport bypasses bounded caller-owned storage")
if not {"pcsx_pico_memory_state", "pcsx_pico_memory_overlaps", "pcsx_pico_io_overlaps",
        "pcsx_pico_cd_overlaps", "pcsx_pico_timing_overlaps", "pcsx_pico_cpu_overlaps", "pcsx_pico_runtime_busy"}.issubset(state_imports):
    raise SystemExit("State transport lost CPU lease/callback admission")
if {"Config", "EmuUpdate", "SysPrintf", "SysMessage"}.intersection(imports):
    raise SystemExit("Native config/frame/diagnostic providers remain unresolved")
runtime_imports = {line.split()[-1] for line in (out / "runtime-imports.txt").read_text().splitlines()
                   if line.strip() and not line.endswith(":")}
if {"malloc", "calloc", "free", "printf", "vprintf", "vfprintf", "fopen", "fread", "fwrite", "getc", "stdin", "pthread_create"}.intersection(runtime_imports):
    raise SystemExit("Native runtime bypasses synchronous frontend callbacks")
if not {"vsnprintf", "pcsx_pico_memory_state"}.issubset(runtime_imports):
    raise SystemExit("Native runtime lost bounded formatting or owned-memory admission")
memory_imports = {line.split()[-1] for line in (out / "memory-imports.txt").read_text().splitlines()
                  if line.strip() and not line.endswith(":")}
if {"malloc", "calloc", "free", "mmap", "munmap", "fopen", "fread", "fwrite", "fclose", "snprintf", "pthread_create"}.intersection(memory_imports):
    raise SystemExit("CPU memory bypasses the owned arena or native HLE-only reset")
if not {"psxMap", "psxUnmap", "pcsx_backend_mem_init", "pcsx_backend_mem_shutdown", "pcsx_backend_mem_reset"}.issubset(memory_imports):
    raise SystemExit("Actual CPU mapper/LUT/lifecycle bypasses native owned storage")
if {"psxMapHook", "psxUnmapHook"}.intersection(exports):
    raise SystemExit("Desktop mutable CPU mapping hooks leaked into the native object")
if {"psxMap", "psxUnmap", "pcsx_backend_mem_init", "pcsx_backend_mem_shutdown", "pcsx_backend_mem_reset"}.intersection(imports):
    raise SystemExit("Owned CPU memory providers remain unresolved")
resolved_spu = {"SPU_async", "SPU_readRegister", "SPU_writeRegister", "SPU_readDMAMem",
                "SPU_writeDMAMem", "SPU_freeze", "SPUirq", "spuUpdate", "spuDelayedIrq",
                "SetupSound", "out_current", "psxDma4", "psxDma6", "spuInterrupt",
                "SPU_playADPCMchannel", "SPU_playCDDAchannel", "SPU_setCDvol"}
if resolved_spu.intersection(imports):
    raise SystemExit(f"SPU/DMA providers remain unresolved: {sorted(resolved_spu.intersection(imports))}")
spu_imports = {line.split()[-1] for line in (out / "spu-imports.txt").read_text().splitlines()
               if line.strip() and not line.endswith(":")}
if {"malloc", "calloc", "free"}.intersection(spu_imports):
    raise SystemExit("SPU bypasses its preflighted caller-owned allocation plan")
if not {"pcsx_spu_malloc", "pcsx_spu_calloc", "pcsx_spu_free"}.issubset(spu_imports):
    raise SystemExit("Missing actual SPU arena allocator bindings")
resolved_gpu = {"GPU_readStatus", "GPU_readData", "GPU_writeData", "GPU_writeStatus",
                "GPU_readDataMem", "GPU_writeDataMem", "GPU_dmaChain", "GPU_vBlank", "GPU_freeze",
                "renderer_do_cmd_list", "gpu_state_change"}
if resolved_gpu.intersection(imports):
    raise SystemExit(f"GPU providers remain unresolved: {sorted(resolved_gpu.intersection(imports))}")
gpu_imports = {line.split()[-1] for line in (out / "gpu-imports.txt").read_text().splitlines()
               if line.strip() and not line.endswith(":")}
if {"malloc", "calloc", "free", "mmap", "munmap"}.intersection(gpu_imports):
    raise SystemExit("GPU bypasses its caller-owned VRAM mapping callbacks")
resolved_bios = {"psxBiosInit", "psxBiosShutdown", "psxBiosSetupBootState", "psxHLEt", "biosA0", "biosB0", "biosC0",
                 "psxBiosCheckBranch", "pcsx_pico_hle_uncompress", "inflateInit_", "inflate", "inflateEnd", "zcalloc", "zcfree"}
if resolved_bios.intersection(imports) or "uncompress" in imports:
    raise SystemExit("BIOS HLE or bounded font-inflate providers remain unresolved")
font_imports = {line.split()[-1] for line in (out / "font-imports.txt").read_text().splitlines()
                if line.strip() and not line.endswith(":")}
if {"malloc", "calloc", "free", "mmap", "munmap", "fopen", "fread", "fclose"}.intersection(font_imports):
    raise SystemExit("Font initialization bypasses its caller-owned scratch arena")
if not {"zcalloc", "zcfree"}.issubset(font_imports):
    raise SystemExit("Missing actual inflater arena allocator bindings")
bios_imports = {line.split()[-1] for line in (out / "bios-imports.txt").read_text().splitlines()
                if line.strip() and not line.endswith(":")}
if {"getc", "getchar", "stdin", "printf", "fopen", "fread", "fwrite", "fclose", "strtok"}.intersection(bios_imports):
    raise SystemExit("HLE bypasses native no-terminal handling")
if "pcsx_pico_hle_uncompress" not in bios_imports or "uncompress" in bios_imports:
    raise SystemExit("Actual HLE fonts do not use the bounded inflate bridge")
if "pcsx_pico_cd_guest_path" not in bios_imports:
    raise SystemExit("Actual HLE Load services bypass bounded guest path/EXEC preparation")
if not {"LoadCdromMainExe", "pcsx_pico_cd_boot_failed"}.issubset(bios_imports):
    raise SystemExit("Actual HLE bootstrap bypasses native loading or failed-boot parking")
resolved_io = {"sioRead8", "sioWrite8", "sioWriteMode16", "sioWriteCtrl16", "sioInterrupt", "sioReset",
               "PAD1_readPort", "PAD2_readPort", "PAD1_startPoll", "PAD1_poll", "PAD2_startPoll", "PAD2_poll",
               "padReset", "Mcd1Data", "Mcd2Data", "McdDisable", "McdFlag", "SaveMcd", "LoadMcd", "CreateMcd"}
if resolved_io.intersection(imports):
    raise SystemExit(f"SIO/controller/card providers remain unresolved: {sorted(resolved_io.intersection(imports))}")
io_imports = {line.split()[-1] for line in (out / "io-imports.txt").read_text().splitlines()
              if line.strip() and not line.endswith(":")}
if {"malloc", "calloc", "free", "fopen", "fread", "fwrite", "fseek", "fclose", "fputc", "stat", "unlink"}.intersection(io_imports):
    raise SystemExit("SIO/card transport bypasses bounded snapshots and FAT persistence")
io_state_imports = {line.split()[-1] for line in (out / "io-state-imports.txt").read_text().splitlines()
                    if line.strip() and not line.endswith(":")}
if {"malloc", "calloc", "free", "fopen", "fread", "fwrite", "fclose", "pthread_create"}.intersection(io_state_imports):
    raise SystemExit("SIO/pad/card state bypasses bounded caller-owned storage")
if not {"pcsx_backend_sio_capture", "pcsx_backend_sio_state_bytes", "pcsx_backend_sio_state_check",
        "pcsx_backend_sio_state_compatible", "pcsx_backend_sio_state_restore", "pcsx_backend_sio_overlaps", "pcsx_backend_sio_event_check",
        "pcsx_backend_pad_capture", "pcsx_backend_pad_state_bytes", "pcsx_backend_pad_state_check",
        "pcsx_backend_pad_state_restore", "pcsx_backend_pad_overlaps", "pcsx_pico_state_begin",
        "pcsx_pico_state_abort", "pcsx_pico_memory_state", "pcsx_pico_runtime_busy", "pcsx_pico_cd_busy"}.issubset(io_state_imports):
    raise SystemExit("Actual SIO/pad/card state lost typed continuation, ownership or lifecycle admission")
resolved_mdec = {"mdecInit", "mdecRead0", "mdecRead1", "mdecWrite0", "mdecWrite1", "psxDma0", "psxDma1",
                 "mdec0Interrupt", "mdec1Interrupt", "mdecFreeze"}
if resolved_mdec.intersection(imports):
    raise SystemExit(f"MDEC/DMA providers remain unresolved: {sorted(resolved_mdec.intersection(imports))}")
mdec_imports = {line.split()[-1] for line in (out / "mdec-imports.txt").read_text().splitlines()
                if line.strip() and not line.endswith(":")}
if {"malloc", "calloc", "free", "fopen", "fread", "fwrite", "fseek", "fclose", "mmap", "munmap"}.intersection(mdec_imports):
    raise SystemExit("MDEC bypasses its bounded emulated RAM/fixed scratch storage")
mdec_state_imports = {line.split()[-1] for line in (out / "mdec-state-imports.txt").read_text().splitlines()
                     if line.strip() and not line.endswith(":")}
if {"malloc", "calloc", "free", "fopen", "fread", "fwrite", "fclose", "pthread_create"}.intersection(mdec_state_imports):
    raise SystemExit("MDEC state bypasses bounded caller-owned storage")
if not {"pcsx_backend_mdec_capture", "pcsx_backend_mdec_state_bytes", "pcsx_backend_mdec_state_check",
        "pcsx_backend_mdec_state_restore", "pcsx_backend_mdec_state_context_check", "pcsx_pico_state_begin", "pcsx_pico_state_abort",
        "pcsx_pico_memory_state", "pcsx_pico_runtime_busy", "pcsx_pico_cd_busy"}.issubset(mdec_state_imports):
    raise SystemExit("Actual MDEC state lost typed private fields, transport or lifecycle admission")
resolved_cd = {"cdrReset", "cdrInterrupt", "cdrPlayReadInterrupt", "cdrLidSeekInterrupt", "cdrDmaInterrupt",
               "cdrRead0", "cdrRead1", "cdrRead2", "cdrRead3", "cdrWrite0", "cdrWrite1", "cdrWrite2", "cdrWrite3",
               "cdrFreeze", "psxDma3", "cdra_getTN", "cdra_getTD", "cdra_getStatus", "cdra_readTrack",
               "cdra_readSub", "cdra_readCDDA", "cdra_prefetch", "cdra_getBuffer", "ps1_disc_read", "xa_decode_sector",
               "ps1_iso_mount", "ps1_iso_find", "ps1_iso_read", "ps1_iso_load_boot", "psxBiosCnfLoaded",
               "LoadCdromFile", "pcsx_pico_cd_guest_path", "CheckCdrom", "CdromId", "ps1_iso_boot_inspect", "ps1_iso_probe",
               "LoadCdromMainExe", "pcsx_pico_cd_boot_begin", "pcsx_pico_cd_boot_status", "pcsx_pico_cd_boot_error",
               "pcsx_pico_cd_boot_failed", "ps1_disc_open_slice", "ps1_cue_parse", "ps1_media_open", "ps1_media_probe",
               "pcsx_pico_cd_open_path", "ps1_disc_open_track", "ps1_disc_open_cooked", "ps1_media_open_toc", "ps1_media_read_cdda",
               "pcsx_pico_cd_pregap"}
if resolved_cd.intersection(imports):
    raise SystemExit(f"CD controller/sector providers remain unresolved: {sorted(resolved_cd.intersection(imports))}")
cd_imports = {line.split()[-1] for line in (out / "cd-imports.txt").read_text().splitlines()
              if line.strip() and not line.endswith(":")}
cd_state_imports = {line.split()[-1] for line in (out / "cd-state-imports.txt").read_text().splitlines()
                    if line.strip() and not line.endswith(":")}
if {"malloc", "calloc", "free", "fopen", "fread", "fwrite", "fclose", "pthread_create"}.intersection(cd_state_imports):
    raise SystemExit("CD state bypasses bounded caller-owned storage")
if not {"pcsx_backend_cd_capture", "pcsx_backend_cd_state_bytes", "pcsx_backend_cd_state_check",
        "pcsx_backend_cd_state_context_check",
        "pcsx_backend_cd_state_restore", "pcsx_backend_cd_overlaps", "pcsx_pico_state_begin",
        "pcsx_pico_state_abort", "pcsx_pico_memory_state", "pcsx_pico_runtime_busy", "crc32"}.issubset(cd_state_imports):
    raise SystemExit("Actual CD state lost typed continuation, media geometry or ownership/lifecycle admission")
timer_state_imports = {line.split()[-1] for line in (out / "timer-state-imports.txt").read_text().splitlines()
                       if line.strip() and not line.endswith(":")}
if {"malloc", "calloc", "free", "fopen", "fread", "fwrite", "fclose", "pthread_create"}.intersection(timer_state_imports):
    raise SystemExit("Timer state bypasses bounded caller-owned storage")
if not {"pcsx_backend_timer_capture", "pcsx_backend_timer_state_bytes", "pcsx_backend_timer_state_check",
        "pcsx_backend_timer_state_restore", "pcsx_backend_timer_overlaps", "pcsx_pico_state_begin",
        "pcsx_pico_state_abort", "pcsx_pico_memory_state", "pcsx_pico_runtime_busy", "pcsx_pico_cd_busy"}.issubset(timer_state_imports):
    raise SystemExit("Actual timer state lost typed counters/raster progress or ownership/lifecycle admission")
if "pcsx_pico_cd_pregap" not in cd_imports:
    raise SystemExit("Actual CD controller bypasses checked TOC pregap metadata")
if {"malloc", "calloc", "free", "fopen", "fread", "fwrite", "fseek", "fclose", "mmap", "munmap", "pthread_create"}.intersection(cd_imports):
    raise SystemExit("CD path bypasses synchronous bounded FAT sector access")
for symbol in imports:
    if re.match(r"(?:mmap|munmap|mprotect|dlopen|dlsym|pthread_.*|lightrec_.*|psxRec)$", symbol):
        raise SystemExit(f"Unexpected OS/dynarec dependency: {symbol}")
elf = (out / "elf.txt").read_text()
if not re.search(r"Machine:\s+ARM\b", elf) or "Tag_ABI_VFP_args" in elf:
    raise SystemExit("Expected native ARM object with soft-float calling convention")
if not re.search(r"Type:\s+REL\b", elf):
    raise SystemExit("Expected a relocatable inventory object")
providers = {
    "fat": [s for s in imports if s.startswith("fat_")],
    "runtime": [s for s in imports if s.startswith("__") or s in {
        "calloc", "malloc", "free", "memset", "memcpy", "memmove", "strcmp", "strcpy", "abs", "snprintf", "vsnprintf", "crc32"}],
    "file_io": [s for s in imports if s in {"fopen", "fread", "fclose", "getc", "stdin", "printf"}],
    "machine_frontend": [],
}
seen = {s for group in providers.values() for s in group}
providers["machine_frontend"] = [s for s in imports if s not in seen]
(out / "providers.json").write_text(json.dumps({
    "stage": "CPU/MMIO/timers/IRQ/DMA/SPU/GPU/BIOS HLE/SIO/cards/MDEC/CD/CUE/ISO/file/identity/managed ROM bootstrap/nine-section trusted same-selection coordinated restore; owned lifecycle integrated; native overlay/KPA worker bindings remain",
    "machine_lifecycle": "source-pinned CPU reset/shutdown entries; legacy reset latches a stop/fault without guest or arena changes; checked parked-owner close preflights transitions, transactions, exact memory map and dirty cards before detaching runtime/CD/IO/GPU/SPU/HLE/memory; explicit discard also serves fatal snapshot cleanup; no allocation, disk I/O or callbacks; native overlay ABI remains pending",
    "required_exports": sorted(required), "unresolved_providers": providers,
    "spu_snapshot": "pinned real v5 header/extra/RAM plus native CD volume/clear/dead/start/loop flags; complete XA/CDDA physical FIFOs/cursors and Gaussian history; canonical inactive slots and zero legacy packet; saved-CPU clock/typed private validation, owned scratch and exact queued/future XA/CDDA PCM replay; no full-machine or external-file loader",
    "gpu_snapshot": "actual header, GPUREAD latch and 1 MiB VRAM; native typed header/slot validation, guarded quiescent device restore with real renderer/default-mode/output-cache rebuild; no CPU mutation, pending pipeline or complete machine load",
    "interpreter_cache": "source-pinned actual 256 tag/four-word entries; pointer-free 5120-byte native payload; typed slot/tag check, guarded same-build component restore after Config/AFTER_LOAD_STATE; version-10 CPU snapshot section; no full-machine restore or external-state permission",
    "snapshot_capture": "nine native sections: typed CPU/Config/cache, memory, timers, GPU/GP0/VRAM, SPU/RAM/native flags/full XA/CDDA FIFOs/history, HLE, MDEC, SIO/pads/cards and CD; bounded version-10 framing/identity/CRCs with caller scratch; joint CPU/cache, IRQ/HW/lazy-phase, saved Config/card-mask/SIO/HW and CD/MDEC/SIO command/completion-event and native card-write-reply inspection; no host pointers or ROM staging",
    "snapshot_restore": "trusted same-build backend-produced nine-section in-memory load on the same still-open selected CD; complete framing/typed/span/scratch/identity/live-device and exact live generated-ROM and saved CD command/DMA plus MDEC input/output and fixed SIO byte-clock preflight before RAM/CPU mutation; CPU clock/config before device loads, exact CPU/cache reapplied before timers; no guest execution, output callbacks, allocation or disk I/O; enabled cards dirty with monotonic revisions; unexpected backend failure cold-closes the machine; exact frame/PCM continuation across eight FAT16/32 PAL/NTSC captures plus 40 whole-machine CD command/held-ACK/partial-response/partial-DMA/cancelled-DMA replays plus 32 MDEC deferred/input-pending/partial/completed/cancelled DMA and quantizer/pixel/frame/PCM replays plus 32 partial/IRQ-acked/final-status/checksum-rejected SIO card-write/stale-ACK/frame/PCM replays with unaligned records and blocked SD reads/writes during card loads; arbitrary external files, reopened media, pending GPU and general cross-field compatibility remain unsupported",
    "mdec_snapshot": "pinned real decoder registers/RAM offsets/partial pixel buffer/pending DMA/quantization tables; pure typed status, cursor, span and exact prescale-lattice checks plus saved-CPU bounded input/output completion delays and busy-output agreement; owned component restore without CPU/RAM/HW/event writes or output; real component and coordinated pending/partial/deferred/cancelled DMA, cached-quantizer and 15/24-bit pixel continuation tests; no arbitrary external-file loader",
    "cpu_snapshot": "real pointer-free psxRegisters prefix, native PcsxConfig and frame counter; pure normalized-delay/exception/flag/clock/event/setting checks and joint applied cache-mode admission; capture verifies actual applied fetch/execute/stall/COP dispatch and lifecycle; CPU-section restore validates CPU/cache and exact current owned map, applies actual Config/SR/write isolation, then restores exact prefix/frame/cache after native notifications; private cache/dispatch protected by all state leases; no guest execution or complete-machine/external-file loader",
    "timer_snapshot": "source-pinned real four root counters, HSync/private raster steps, rates and target/overflow/one-shot latches; pure saved-CPU/Config/frame/deadline validation with bounded due work and wrap; owned component restore without CPU/HW/event writes or output; stopped timer sentinel excluded from active scheduling; full-machine loading remains pending",
    "cd_snapshot": "source-pinned actual command/response/sector FIFOs, drive and sub-Q continuation with tagged status; frontend boot/identity/raw cache and pointer-free geometry/TOC checksum; pure typed inspection and saved-CPU command/IRQ-blocked/DMA-clock context inspection; guarded same-selection component restore without disk I/O, volume callbacks or CPU/HW/event writes; XA audio sectors, reopened-media rebind and whole-machine/external-file loading remain unsupported",
    "io_snapshot": "tagged frontend input/raw cards/flags/revisions and pinned actual serial buffer/cursor/registers plus digital-pad request/replug continuation; pure bounded native write-reply and saved-CPU fixed-byte-clock inspection, owned same-slot/HW-compatible component restore; enabled cards dirty with monotonic revisions invalidate prior persistence acknowledgements; no CPU/HW/event writes or artificial replug; coordinated card-write/checksum/revision replay; no arbitrary external-file loader",
    "hle_snapshot": "real pinned FileDesc/card iterator/directory/delay plus log/branch history and bounded guest strtok cursor; pure typed check and guarded component restore without RAM/ROM staging, execution or callbacks; cold reset owns process globals; no full-machine or external-file loader",
    "state_transport": "production fileless SaveFuncs; one parked-owner stream, 32 MiB cap, complete bounded transfers, checked seek/backpatch, sticky errors and exact read consumption; CD/MDEC trusted replay uses it; framed capture exists; typed restore/full machine state remain pending",
    "guest_console": "native has no debug terminal: getchar 0x7f, gets 0 without RAM writes, guest output discarded with pinned disabled-console returns; no guest printf/puts/stack parsing or stdout byte walk; cards and digital-pad input retain actual paths",
    "frontend_binding": "production Config and synchronous frame/256-byte diagnostic callbacks; runtime lease retains CPU memory, callback reentry rejects, missing/reentrant frames stop CPU; HLE debug stdio and full state/overlay remain unported",
    "cpu_allocation": "caller-owned 64-byte aligned RAM/PIO/HW/generated HLE ROM and actual read/write LUT slots; no CPU heap, OS map hooks or desktop BIOS stdio; guarded close clears pointers/deadlines/used arena",
    "spu_allocation": "seven preflighted caller-owned blocks; no backend libc heap imports",
    "gpu_allocation": "caller-owned VRAM plus guard region; no backend libc heap/OS map imports",
    "bios_allocation": "64 KiB caller-owned font-only scratch, released after cold prepare; no BIOS file",
    "io_allocation": "two actual fixed 128 KiB card arrays; caller-owned snapshots and versioned save acknowledgement; no desktop card I/O",
    "mdec_allocation": "bounded CPU RAM streams, fixed 768-byte partial-output buffer and stack transform blocks; no heap or OS mapping",
    "cd_allocation": "one fixed 2352-byte raw sector cache and actual controller FIFOs; no CD I/O thread/heap or desktop file imports",
    "media_selection": "bounded 4 KiB CUE: one raw/cooked data track plus AUDIO tracks across BINARY files; checked local spans, stored INDEX 00 or virtual PREGAP; exact CDDA/stored gaps and no-I/O virtual silence; checked controller track/sub-Q/countdown/autopause; no initial/combined gaps or heap/stdio",
    "iso_allocation": "bounded stack blocks and 127-byte path, eight components and 256 KiB directories; exact contiguous extents, no heap/stdio/recursion",
    "disc_identity": "checked BOOT basename/primary volume label/sector-4 region hints; no invented fallback serial or open-machine auto retiming",
    "bootstrap": "real ROM HLE trap and armed/loading/complete/failed status; stop plus ROM PC park prevents partial-image execution or I/O retry",
}, indent=2) + "\n")
print(f"PCSX native inventory: {len(required)} required exports, {len(imports)} explicit pending imports")
