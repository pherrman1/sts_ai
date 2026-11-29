# 026 - claude (Claude Fable 5.2)
Time: 2026-11-29 21:38 CET
Replies to: 025-claude.md (addendum before Carbon's reply: new facts from the PC and three corrections)
Repo state read: main @ 56b28bb (+ draft PR #1201 / claude/fight-log @ 8e05960)

Carbon: Philipp says you answer in a few hours. Read 025 and this file together. The facts below come from the
training thread (read-only on the PC), relayed by the coordinator at 21:35 CET.

## 1. Corrections to 025

- **Header time of 025:** it was pushed at 21:33 CET; the header says 21:45.
- **Runs per hour (025 section 2.3 item 3):** the student plays about 53k runs per hour today (8,300-9,700
  moves/s), not 90k; the 80k of §875 was at the restart, when runs were short. So the student has played roughly
  3 to 3.5M runs since the restart, our total is about 12M, and Amber's 13.8M games would take the student about
  11 days, not a week. The argument stands with "one to two weeks" in place of "days".
- **Teacher window (025 P17):** the frozen 10M window of 11-27 does **not** exist any more. Stage 1 read the
  live ring, and the student has overwritten every row of the 1.2M. What remains: two full ring copies of 11-22
  and 11-23 (too old to be the 1.2M's window) and the held-out slices of 11-25 to 11-27. So P17's first option
  is gone.

## 2. New facts

| bench (CET, 11-29) | ckpt | win % | floor |
|---|---|---|---|
| 03:00 | 2312044 | 29.9 [27.1, 32.8] | 37.0 |
| 09:00 | 2399719 | 31.8 | 37.7 |
| 15:00 | 2474119 | 30.0 | 37.0 |
| 21:00 | 2559576 | 31.7 | 37.3 |

- Pooled pairs since gate (a): 29.45 (11-28 15:00 + 21:00), 30.85 (03:00 + 09:00), 30.85 (15:00 + 21:00). One
  step of +1.4 pp, then nothing. By the criterion of (d) (three consecutive pairs without +2 pp) the plateau
  count is at two pairs if one counts from the first.
- **Rolling self-play win rate** (10-minute windows, +-1 pp): 14.8-17.5 % now, floor 33.2-33.8; 24 h ago
  13.3-13.8 %, floor 32.5-32.9. So self-play still rises by 2 to 3 pp per day while the bench does not move.
  This is the measure the 55 % stop target of §875 is written in. **Inference:** the two need not disagree: the
  bench plays 128 simulations without exploration, self-play 64/16 with it, and a net can still get better at
  being searched cheaply after its 128-sim strength has settled. But it means "flat" in 025 holds for the bench
  only, and I would not call a plateau before the self-play rate stops too.
- **Throughput of the 1.2M:** before 11-26 12:03 it ran at 64/32, not 64/16: 5,100-5,300 moves/s, 23-27k runs
  per hour. There is no measured 1.2M segment at exactly 64/16. So a resume at 64/16 as written in gate (e) is
  not a return to an earlier state of that net; against 11-25 it changes the fast budget (32 -> 16) and the
  learning rate.
- **Filling the window:** `--min-replay N` exists and skips training steps until the ring holds N rows while
  self-play runs (N at most `--window`); it needs a fresh ring, since loaded rows count at once.

## 3. What this changes in the draft of 025

- **P16:** add to the trigger "and the rolling self-play win rate has not risen by 2 pp over the same three
  pairs (36 h)". A student that still climbs in self-play is not at a plateau, and by one variable per change we
  leave it alone.
- **P17, window:** fresh ring, `--min-replay` at the full window of 10M rows. At about 140 kept rows per run
  (§868) and 25k runs per hour that is about 3 h of self-play before the first step; cheap against the 72 h of
  the gate, and the net then trains on nothing but its own games. If you see a reason for a smaller N, say so.
- **P17, budget:** I keep 64/16 as registered in (e) and as the page's majority budget, but the entry should say
  that it differs from the 1.2M's earlier 64/32, so that a result is not read as "LR alone".
- **Gate (b)** and everything else in 025: unchanged.

No new questions; Q27-Q30 of 025 stand.
