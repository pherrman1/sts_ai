# Amber self-play run (operation)

Last verified: 2026-11-30 against main `b78188e` (`tools/az_bench/selfplay.py`) and ledger-06 §875.

> **Review note.** Philipp has not yet reviewed this page. It describes what `selfplay.py` does and what the ledger
> records about the live run. The PC's own scripts (watchdog, bench scheduler, seed switch, the
> `wd_current.env` wrapper) live on the PC and are not in the repository. Where this page names them, the
> statement comes from the ledger and is **Unverified** in code.

## Purpose

How the Gen-2 [Amber stack](../architecture/amber-stack.md) training run is started, resumed, steered
and stopped, what it writes, and what must not change while it runs. Flag details are in
[selfplay.py flags](selfplay-py-flags.md); benches are in [Amber benchmarks](../evaluation/amber-benchmarks.md).

## Current implementation

### Where the run lives

- **Machine.** The run is on Philipp's PC (Ryzen 5 7500F 6c/12t, RTX 3060 Ti 8 GB, §817), not in a cloud
  session.
- **Code.** It runs from a pinned checkout with a native module built from a pinned commit. At the
  2026-11-27 12:31 CET restart these were `ds_repo` at main `0da14b3` and the module from `a4d14b9` (§875).
  Merges to `main` do not reach the run until someone redeploys it.
- **Run directory.** `stage1/amber_scratch/` on the PC (the full path is in §875 `FLAGS_CUR`). It holds
  `--out-dir`, the replay window (`--replay-save` / `--replay-load` both point at `replay/` inside it) and
  the teacher copy `ckpt_teacher_1828683.pt`.
- **Flags.** The run's flag set is the §875 `FLAGS_CUR` code block, which records `wd_current.env` on the
  PC. Per flag, see [selfplay.py flags](selfplay-py-flags.md).
  - `--module-dir` is required, so the wrapper must add it. Whether the wrapper adds anything else (for
    example `--resume`) is **Unverified**.
- **Seeds.**
  - Training runs use the block 140,000,000 onward. The restart was at seed-base 140,000,000 + 8,773,239
    seeds used.
  - The PC script `seed_switch.sh` moves the run to 200,000,000–209,999,999 at about 149.95M, and stops it
    with a HOLD at about 209.95M (§875).
  - Benches use 160,200,000–160,200,999 ([Amber benchmarks](../evaluation/amber-benchmarks.md)).
  - `selfplay.py` is not listed in `tools/seed_guard.sh`, which passes it through unchecked.

### Start, resume, fresh start

| Start | Flags | What happens (code) |
| --- | --- | --- |
| Resume | `--resume CKPT` | Loads net, optimizer (groups by position), counters and, with `--explore-resume`, the exploration state. A checkpoint that lacks a non-optional parameter is refused. Optional parts (aux head, encounter gates) start fresh and are printed as `# resume …: not in the checkpoint, starting fresh`. Seeds continue at `--seed-base + counters.seeds_used`, so runs in flight at the save are dropped and their seeds are not reused |
| New run from weights | `--init-net CKPT` | Copies every tensor of matching name and shape, and prints `# init-net CKPT: fresh [...]` (an empty list means a clean load, §875 stage 2). New optimizer and counters |
| New run from weights, counters kept | `--init-net CKPT --init-counters CKPT2` | As above, with the counters (step, seeds, ascension, ...) taken from `CKPT2`. §875 stage 3 used this |
| Cold start | neither | Fresh net. Training starts once the window holds `--min-replay` samples |

Further rules on resume:
- `--rng-fix`, `--intent-emb` and `--select-many-bits` must be passed again. A checkpoint trained with
  the latter two refuses to load without them.
- **Replay window.** `--replay-load DIR` loads only if `DIR/state.json` `extra.step` equals the resumed
  checkpoint's step and the layout matches (`Replay.check_layout`). Otherwise the run prints
  `# replay-load …: NOT loaded (…)` and continues with an **empty** window.
  - The window is saved only when the process exits (`--replay-save`, in the `finally` block after the
    final checkpoint).
  - So a resume keeps the 10M-sample window only from the **final** checkpoint of a clean exit. A periodic
    `ckpt_*.pt` of a crashed process resumes with an empty window.
- **The watchdog.** The PC watchdog checks health after a resume. In §875 it stopped the first 12:27
  resume after 2 min, because the mean floor was 14.9 < 15 while only short runs had ended. It was
  re-armed with a warm-up. The watchdog script (`mem_watchdog6`) is on the PC.

### Live control files in `--out-dir`

`selfplay.py` reads these at every report (`--report` seconds; 30 in §875):

| File | Effect | After use |
| --- | --- | --- |
| `STOP` | Clean stop: final checkpoint, then the replay save | stays |
| `KICKSTART_LAMBDA` | Teacher weight λ in [0, 1] (with `--teacher-ckpt`); also read at start. §875: λ 0.5; P16's change is λ → 0 | stays |
| `LR_ANNEAL` | `STEPS [FINAL]`: a cosine anneal from the current step | renamed `.applied` / `.rejected` |
| `ASCENSION` | Ascension for runs started from now on; the curriculum continues from it | renamed `.applied` / `.rejected` |
| `SAVESCUM_OFF` | Only with `--savescum` (not used by the live run) | stays |

With `--curriculum` the ascension comes from the checkpoint counters. The curriculum steps up when the
rolling Heart-kill rate is at least `--curriculum-winrate`. §875 sets 1.01, which a rate cannot reach, so
the curriculum never steps up on its own (**Inference** from the comparison in `main`).

### Outputs in `--out-dir`

| File | Written | Content |
| --- | --- | --- |
| `metrics.jsonl` | one row per `--report` seconds, appended | counters, losses, throughput, time split, win rates; the dashboard reads it |
| `status.json` | replaced each report (`status.json.tmp` then rename) | the latest row |
| `ckpt_<step>.pt` | every `--ckpt-minutes` (default 30) and at exit | see the checkpoint format in [amber-stack.md](../architecture/amber-stack.md#invariants-and-assumptions). A save that would overwrite the `--resume` file is written as `ckpt_<step>_r<runs>.pt` |
| `stall_log.jsonl` | `--stall-log` | one record per stall |
| `heart_runs.jsonl.gz` | `--heart-log RATE` | every Heart kill plus sampled Heart runs |
| `--replay-save` dir | at exit | `.npy` arrays plus `state.json` (written to `DIR.tmp`, then renamed) |

Stdout carries `#`-prefixed status lines and, at exit, one JSON line `{"final_checkpoint": …, "errors": …,
"counters": …}`.

**Dashboard.** `python3 tools/az_bench/selfplay_dashboard.py OUT_DIR PAGE.html [--title …] [--started …]`
writes one self-contained HTML page from `metrics.jsonl`. It does not import `selfplay.py`.

### Changing the live run

The §875 gate rules govern changes during the gates:
- No other live changes.
- Afterwards one variable per change, with at least 2 benches (12 h) between changes.
- Every start needs Philipp's typed go. The 2026-11-30 gate amendment adopts the P16 / P17 rules but
  keeps this requirement.

The current gates, bench results and the next planned test are kept in §875 and its follow-ups, not on
this page.

## Important data flow

1. The PC wrapper starts `selfplay.py` with `FLAGS_CUR` plus the wrapper's own arguments.
2. Every 30 min and at exit the process writes a checkpoint. At exit it also writes the replay window.
3. The PC bench scheduler (`bench_run.sh`, on the PC) periodically runs a frozen-net `selfplay.py` on
   the bench seeds ([Amber benchmarks](../evaluation/amber-benchmarks.md)). Training was paused for some
   benches (§863).
4. Results enter the ledger by hand: §875's bench table and new § entries.

## Invariants and assumptions

Do not break these while the run uses them:
- The paths `tools/az_bench/selfplay.py` and `tools/az_bench/selfplay_dashboard.py`.
- Every CLI flag and its default. The run relies on 33 defaults it does not pass
  ([flag table](selfplay-py-flags.md), status "live default"). Three of them size replay arrays.
- The checkpoint and replay formats (state_dict key names, optimizer group order, counter keys,
  `explore_state` layout, replay array names, dtypes and shapes).
- The `metrics.jsonl` / `status.json` keys, the output file names, the control file names, and the stdout
  lines above.
- The process command line matching `selfplay.py.*--min-replay`. The repo's probe scripts use this pattern
  to detect a running bench (`pgrep -f`, `docs/experiments/evidence/leaf_rollout_mix_20261129/run_arms.sh`,
  `.../amber_combat_gap_20261127/x4/x4_chain.sh`). Whether the PC scripts use it too is **Unverified**.
- The `RunDriver(...)` kwargs and the `take_samples` / `stats()` dict keys. These are the module API that
  `selfplay.py` uses; a change must ship the module and the script together.

## Relevant code

- `tools/az_bench/selfplay.py`: `main` (resume / init-net, the control files in the report loop,
  `save_ckpt`, the final `replay.save`), `Replay.save` / `check_layout` / `load`, `lr_anneal_factor`,
  `load_opt_state`.
- `tools/az_bench/selfplay_dashboard.py`.
- `tools/az_bench/capacity_probe.py`: the §875 stage-1 distillation (`--arch-ckpt`).

## Known limitations

- **The wrapper, watchdog, bench scheduler and seed switch are not in the repository.** The exact
  arguments of the live start and of the gate benches are therefore known only from the ledger.
- **The replay window survives only a clean exit** (above).
- **No checked-in profile of the live flag set.** The ledger code block is the record.

## Open questions

- Which run facts (full paths, resume procedure, watchdog thresholds) should be in the repository?
  (2026-11-30 refactor inventory, question to Philipp.)
- Should `bench_run.sh` and `wd_current.env` be checked in? (Same inventory.)
