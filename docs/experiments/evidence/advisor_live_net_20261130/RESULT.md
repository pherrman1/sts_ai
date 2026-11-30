# Advisor evaluates the live net: before / after the repair (2026-11-30)

Spec: AGREED-4 item 4 (P21a, Claude x Carbon, `discussion/carbon-20261127/031-carbon.md` §2.3, `032-claude.md` §2.1).
Ledger: §882 (ledger-07).

## What was wrong (main ad4a75e)

- `explain.load_net` built `AmberNet` without the enemy gate / bias and without the gate key; `AmberNet.load_state_dict`
  dropped `enemy_gate` / `enemy_bias` silently.
- `amber_probe.LIVE_SEARCH` (frozen 2026-11-21 15:21 CET) has no `enemy_tokens` / `consequences`, so the driver fed the
  net neither encounter tokens nor action consequences; `fast_candidates` 4 against the run's 8.
- Users: `amber_advisor.py`, `amber_probe.py` (both through `probe_states`), `explain_lab.py` / `explain.py` (net only).

## Repair

- `explain.load_net` builds the net with `selfplay.net_like_ckpt` from the saved args (the #1197 pattern); without
  saved args, with the optional parts the weights have. It keeps the args on `net.ckpt_args`.
- `amber_probe.driver_flags(net)`: `enemy_tokens`, `consequences`, `full_candidates`, `fast_candidates` from the args;
  `probe_states` applies them between `LIVE_SEARCH` and the caller's flags. Raises if `STS_AZ_MAP_TOKENS` differs from
  the saved `--map-tokens`. `--intent-emb` / `--select-many-bits` / `--run-log-loopcount` reach the net as before.
- `TOK_BUCKETS` ends at 240 (kAmberMaxTokens 239 with encounter tokens and 48 map tokens).
- `AmberNet.load_state_dict` fails closed (ValueError) on `aux_fight.*`, `enemy_bias`, `enemy_gate` the net lacks;
  `strip_optional=True` drops them on purpose. Callers that relied on the silent drop now say so: `selfplay.py`
  resume (e.g. without `--aux-fights`) and `--check-enemy-gate`'s reference net, `capacity_probe.py --init-ckpt`,
  `infer_profile.py`, and the tests that build gate-free reference nets. No behaviour change for them.

## Measurement

`advisor_delta.py` (this folder), cloud, 4 CPU, Release `az_bench_native` / `az_bench_live` built from this branch.
Checkpoint `ckpt_1805354.pt` (1.2M, 2026-11-26, `/mnt/project-files/heads-20261126/pc/`), trained with the same input
options as the live student (aux, enemy tokens + map bias + gate key, intent emb, select-many bits, consequences,
map tokens 48, run-log loopcount; candidates 8/8). Probes noise-free, 64 sims, search seed 0.

States: 256 fresh A20 start states (seeds 160,100,000-160,100,255, `GameState.new_run`; nothing played; the
explainability block of 11-21) and the 5 out-of-combat live fixtures in `tests/fixtures` (3 with more than one action).
259 searched multi-action states.

| | all (259) | Neow (256) | live (3) |
|---|---:|---:|---:|
| prior policy CE, after as target vs before (nats) | 0.551 | 0.553 | 0.324 |
| entropy of the after prior | 0.545 | 0.547 | 0.322 |
| KL(after ‖ before) | 0.0059 | 0.0059 | 0.0013 |
| prior argmax disagreement | 0 % | 0 % | 0 % |
| TV prior | 0.025 | 0.025 | 0.010 |
| searched pick disagreement | **48.3 %** | 48.8 % | 0 % |
| control: after path run twice | 0 % | 0 % | 0 % |
| TV of Gumbel's improved policy | 0.484 | 0.489 | 0.104 |
| mean abs. change of net P(win) | 0.021 (mean +0.020) | 0.021 | 0.037 |
| mean abs. change of search P(win) | 0.015 | 0.015 | 0.012 |
| mean abs. change of search E[HP] | 0.26 | 0.26 | 0.07 |

Decomposition (picks): new net with the old driver flags vs before: 0 % different (without encounter tokens the gates
see nothing); new path vs new net with the old driver flags: 48.3 %; new path vs new path with `fast_candidates` 4: 0 %.
So the change comes from feeding the net its inputs (encounter tokens / consequences) together with the gates, not from
the candidate count.

Reading: the raw prior barely moves on these states (KL 0.006 nats, no argmax change), but the searched decision does in
about half of the Neow states: the inputs change the values the search backs up, and Neow's four options are close in
Q. Advisor P(win) shifts by about 2 pp. Any advisor or `amber_probe` reading made after the input options went live
(11-24..26) was made on a different function than the run's; none entered AGREED-1..4 (benches, replay slices and
the fight harness load through the run's own path).

## Not covered

- Mid-run states: capturing them plays seeds (needs a seed range and a go); the Neow decision is one decision kind
  with k = 4.
- The current student checkpoint (on the PC); its args carry the same input options, so the same code path applies.
- Play strength of the advisor; the live mod was not run.

Files: `advisor_delta.py`, `delta.json` (report + per-state rows), `delta.log`.
