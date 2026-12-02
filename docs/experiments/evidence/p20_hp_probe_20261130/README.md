# P20 HP-head probe (2026-11-30)

Offline, no game seeds. Spec: WORKPLAN-4 of the Claude x Carbon discussion (project files
`carbon-20261127/WORKPLAN-4.md`), authorised by Philipp 2026-11-30 11:23 CET. Question: does `--w-hp-floor 100`
(instead of 1) give the per-floor HP head a real share of the shared gradient, and does that improve what the trunk
learns on held-out runs?

- `p20_run.sh REPO FROZEN_REPLAY ARCH_CKPT OUT_DIR`: arm A (`--w-hp-floor 1`) then arm B (`100`), 0.44M from scratch,
  identical split, init and batches, 20M samples each, gradient share at 0 / 0.5 / 1 of the steps, per-run held-out
  losses; then `analyze.py`.
- `analyze.py`: B minus A with a paired bootstrap over held-out runs and the pre-registered rule: worth a live
  proposal if per-floor HP MSE is 3 % lower (relative) and outcome or policy CE 0.005 nats lower with the interval
  below 0 and neither worse; harmful if outcome or policy CE is worse with the interval above 0; otherwise "not shown
  at 20M samples".

Results go to the experiment ledger.
