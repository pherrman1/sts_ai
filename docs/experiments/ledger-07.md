<!-- Ledger shard 07: CURRENT append target since 2026-11-30 (see EXPERIMENTS.md "Ledger shards").
     Append new entries below as `## §TBD — title`; tools/ledger_assign.py assigns the number at merge. -->

## §TBD — Advisor repair: `amber_advisor.py` / `amber_probe.py` / `explain*.py` evaluate the checkpoint's net (enemy gates and bias via `net_like_ckpt`, driver input flags from the checkpoint, fail-closed loading); on 259 fixed states the prior barely moves (KL 0.006 nats, 0 % argmax change) but the searched pick changes in 48 % (control 0 %) → FIXED, tooling only (cloud, 2026-11-30)

**Question (AGREED-4 item 4 / P21a; Philipp chose "Alles, Reparatur jetzt" 2026-11-30 11:05 CET):** the advisor did not
evaluate the live net: `explain.load_net` built it without enemy gate / bias (dropped silently by
`AmberNet.load_state_dict`), and `amber_probe.LIVE_SEARCH` (frozen 11-21) lacks `enemy_tokens` and `consequences`
(and has `fast_candidates` 4, the run 8). How much does the output change once it does?
**Data:** [RESULT](evidence/advisor_live_net_20261130/RESULT.md), `delta.json`, `advisor_delta.py`.
- Repair: `explain.load_net` through `selfplay.net_like_ckpt` (the #1197 pattern), `amber_probe.driver_flags` from the
  checkpoint's args (enemy tokens, consequences, candidate counts; map-token check), last token bucket 240,
  `AmberNet.load_state_dict` fails closed on optional parts unless `strip_optional=True` (resume / reference-net
  callers now pass it; no behaviour change there). Tests in `tests/test_input_fixes.py::AdvisorLoadsLiveNet`.
- Measurement: ckpt_1805354 (1.2M, same input options as the live student), 64 sims noise-free, 256 A20 start states
  (seeds 160,100,000-160,100,255, not played) + 3 multi-action live fixtures.

**Result:** prior policy CE 0.551 nats against an after-entropy of 0.545 (KL 0.006), prior argmax disagreement 0 %, TV
0.025; searched pick disagreement **48.3 %** (control, after path twice: 0 %), improved-policy TV 0.48, net P(win)
+2.0 pp on average, search P(win) |Δ| 1.5 pp. The new net with the old driver flags picks as before (0 %); the
candidate count alone changes nothing (0 %): the shift is the encounter tokens / consequences reaching the gated net.
**Interpretation:** advisor and `amber_probe` readings since the input options went live (11-24..26) were made on a
different function than the run's; none entered AGREED-1..4. Neow is one decision kind (k = 4, close Q); mid-run
states need seeds and are **Open question**.
**Knowledge impact:** this entry; tooling defaults only (no run, no training path changed).
