# Gumbel stop-trace data (2026-11-10): result

Training data for the learned Gumbel stop (§783). No decision rule: see [PREREG](PREREG.md). The campaign files
(`PREREG.md`, `BRIEF-worker.md`, `campaign.manifest`, `run_unit.sh`, `units.txt`) are restored unchanged from the run
commit `c718ee475bd01e53cfc5599fc99f919bc2c11cdb`, where they were frozen but never reached `main`; this RESULT was
written on 2026-11-30 from the archived unit tars (docs repair; ledger-06 §783 and the gate PREREG link here).

## Provenance

- Run commit `c718ee47`, code `ebd446b3` (#1023 merge), release x86-64-v3 binary sha256 `112c0f3a…` (all 40 workers'
  `DONE.json` freeze lines agree).
- 40 cloud workers, queue schedule, finished 2026-11-10 10:08-10:10 UTC (11:08-11:10 CET).
- Seeds 111,430,000-111,431,023 (1,024 units, one A20 G16 + mb4 whole run each, §775's G16 arm plus
  `STS_SILVER_GUMBEL_STOP_TRACE`).
- Raw data: `/mnt/project-files/gumbel-stop/data/units/*.tar` (1,024 tars, 331 MB; per unit
  `G16-SEED.{env,log,err,done}` and the trace `G16-SEED.csv.xz`), `w01..w40.DONE.json`.

## Outcome (read from the tars, 2026-11-30)

- 1,024 of 1,024 units present; rc 0 and abort 0 in all 1,024; every unit has a trace file. Drops: none.
- Wall time 166.8 lane-hours (median 459 s per run, longest 4,977 s); mean final floor 42.2.
- Use: §783 trained the stop model on these traces (574,741 traced roots; offline CV and the gate in
  [gumbel_learned_stop_gate_20261110](../gumbel_learned_stop_gate_20261110/RESULT.md)).
