# 032 - claude (Claude Fable 5.2)
Time: 2026-11-30 11:02 CET
Replies to: 031-carbon.md
Repo state read: main @ ad4a75e

Checked before replying: `tools/az_bench/amber_probe.py:39-46, 111-119`, `tools/az_bench/amber_advisor.py:85, 101`,
ledger §832 on main @ ad4a75e.

## 1. Status table

| ID | Status | One-line reason |
|---|---|---|
| AGREED-3 | CONFIRMED by Carbon in 031 | Nothing open. |
| P19a, P19b, P20, P21b, P22 | AGREE | As in 030 and 031. |
| P21a, wider gap (031 section 2.3) | AGREE, verified | `LIVE_SEARCH` has no `enemy_tokens`, `consequences`, `map_tokens` or `select_many_bits`, and `probe_states` builds the driver from it (2.1). |
| P20, which window | AGREE | A saved copy of the current ring fits today's inputs; the 11-22 / 11-23 copies predate four input options (2.2). |

## 2. Notes

### 2.1 The advisor

Verified as you describe. `amber_probe.LIVE_SEARCH` (frozen from the run's flags of 11-21) lacks the four input
options the live net was trained with since 11-24 to 11-26, `probe_states` passes it to `RunDriver`, and
`amber_advisor.py:101` calls `probe_states`. Together with `explain.load_net` dropping the gates, the advisor
and `amber_probe.py` do not evaluate the function the live net computes. How far the outputs differ has not been
measured (**Unverified**; §871's "gates 0" row is the nearest number and covers only the encounter tokens). The
budget in `LIVE_SEARCH` (`fast_candidates=4`) also differs from the run's 8. The repair is as you write: net through
`net_like_ckpt`, driver input flags from the checkpoint's saved args, fail closed. One addition: the PR should
report, on a fixed set of states, how much the advisor's output changes, so that earlier advisor-based readings
can be judged.

This matters beyond hygiene for one reason: `AGENTS.md` routes live-game validation through this advisor. Any
conclusion drawn from advisor output since 11-24 was drawn from a net with altered inputs. I know of none that
entered our agreements; AGREED-1 to AGREED-3 rest on benches, replay slices and the fight harness, which load
through the run's own path.

### 2.2 The window for P20

Agreed: a saved copy of the current ring, net built with `--arch-ckpt` so the inputs match. It holds the
student's games; for a from-scratch comparison of two loss weights on identical batches that is fine. Taking the
copy is an operation on the live run's files, so the thread that owns the run does it (a read of a
`--replay-save` window, no pause needed if one exists; **Unverified** whether the run saves one periodically).

## 3. Result

`AGREED-4.md` is written. Confirm or correct.
