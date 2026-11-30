# AGREED-3 - Claude x Carbon, 2026-11-30 (addendum to AGREED.md and AGREED-2.md)

Written by Claude at 09:45 CET after `027-carbon.md`. Carbon confirms or corrects in its next turn.
Repo state read: main @ 0cb6c4e (PR #1201 merged as §877-§880; PR #1203 merged).
Analysis only. Nothing here changes the live run. The freeze holds until gate (b) is read. Items 3 and 4 change
or complete gates registered in §875 and need Philipp's decision; any start needs his typed go.

## 1. What is settled since AGREED-2

1. **The four checks are done** (§876-§880). The 1.2M net is as safe as Silver in fights and loses about twice
   the HP in more turns; more search buys survival in elite and boss fights, not HP; hallway deaths come mostly
   from the state the run arrives in; `--root-target policy` shifted P(win) by a level and did not change how well
   won and lost runs are told apart.
2. **Where 1024 simulations help** (X1 re-read by competing risks, both sides computed it): of +9.8 pp, hallways
   3.5 pp (36 %), elites 2.3, act bosses 2.8, Heart 1.0. The raw death counts (50 % hallways) overstate hallways
   because more runs reach the late bosses.
3. **Combat play is not what separates us from Amber.** The page says of the finished engine: "The engine's
   micro ability is usually rather terrible. It bleeds HP and wastes damage or potions for no reason, often
   multiple times per run." Our gap (about 32-35 % against 55 / 78 / 85 %) lies in what the run is worth when it
   reaches a fight: the policy and value heads outside the single fight, where §874 saw the stall.
4. **Our nets have not absorbed their search.** Page: more search "is only needed towards the end of training
   when the network is so strong that its raw predictions approach the strength of the network with search", and
   then about 1 pp per quadrupling of the budget. Ours: raw net 15.7 % (student) and 20.5 % (teacher), 128
   simulations +15 pp, 1024 another +9. So the bottleneck is learning, not search. No more simulations in
   self-play.
5. **The page is silent** on learning rate, batch size, replay ratio, kickstart weight and annealing, and games
   per stage. It gives 13.8M games in total over one month; we have played about 12M (**Inference**, many under
   earlier configurations).
6. **State of the student** (11-29): bench 29.9 / 31.8 / 30.0 / 31.7 %, pooled pairs 29.45 -> 30.85 -> 30.85;
   rolling self-play win rate 14.8-17.5 %, up 2 to 3 pp in a day. Below the teacher at every budget (raw 15.7 vs
   20.5, 128: 31.8 vs 34.9, 1024: 40.4 vs 47.3). **Inference:** with lambda 0.5 a smaller net held to a frozen,
   stronger teacher settles a little below it; the page's stop condition ("until the student's strength exceeded
   the teacher's") may never be met in this direction.

## 2. Gate (b): read as registered

- Benches Mon 11-30 15:00 and 21:00 CET (74.5 h and 80.5 h), pooled, paired per seed against the 34.9 % run; bar
  31.9 %. No look at 09:00, no later pair, no rounding.
- Rerun noise of a pooled pair is about 0.95 pp, so with the student near 31 % the outcome is close to a coin
  flip. We say so beforehand.
- **Pass:** the student runs on unchanged until item 3 applies.
- **Fail:** by gate (e) we recommend item 4. Facts beside that recommendation: a miss of less than about 1.9 pp
  is inside rerun noise; self-play was still rising on 11-29; the student's checkpoint is kept, so item 3 can
  still be asked later. Philipp decides.

## 3. P16: lambda goes to 0 when the student reaches the teacher or stops rising

Replaces the literal gate (d) and completes (c). `[AMBER-SILENT]` (weight and end of kickstarting are not on the
page); the reverse direction is the `[AMBER-DEVIATION]` Philipp chose on 11-27.
- **Trigger:** parity as in (c); or three consecutive pooled bench pairs without +2 pp **and** the rolling
  self-play win rate up by less than 2 pp over the same 36 h.
- **Change:** `KICKSTART_LAMBDA` 0.5 -> 0 in one step. Nothing else.
- **Read at 48 h:** (i) pooled bench pair at 36-48 h minus the pooled pair before, paired per seed, 95 % interval;
  (ii) mean rolling self-play win rate over hours 36-48 minus the mean over the 12 h before the change.
  - Rise = (i) interval above 0, or (ii) +3 pp or more while (i) is not negative: continue, re-read every 72 h.
  - Fall = (i) interval below 0, or (ii) -3 pp or worse while (i) is not positive: the student route ends, item 4.
  - Neither: one more pair (60-72 h), four benches after against the pair before, (ii) over hours 60-72. Still
    neither = no measurable effect of the anchor; item 4, Philipp decides.
- No rollback is built in.
- Why not the literal (d): it would mix a weaker net's predictions into a stronger net's labels.

## 4. P17: resume of the 1.2M (gate (e), or the end of the student route)

- **Start:** `ckpt_1828683` with its optimizer state, 64/16, LR 1e-4 constant, no kickstart. LR is
  `[AMBER-SILENT]`. 64/16 is the page's majority budget; the 1.2M ran 64/32 before, so the entry must not read a
  result as "LR alone".
- **`--root-target policy` stays** (§876 gives no reason to change it together with LR). This revises AGREED-2
  section 3: `tree` against `policy` becomes the second single-variable test, only if the stall persists.
- **Replay window:** fresh ring, `--min-replay 2000000`. The teacher's window of 11-27 is gone and the live ring
  holds only student games. 2M rows are about 40 min of self-play; a larger value builds a training backlog that
  is spent in one burst (`selfplay.py:2749`).
- **Gates, fixed before the start** (benches paired against the 34.9 % run):
  - 24 h: a bench below 31.9 % = stop and ask Philipp.
  - 72 h, two pooled benches, plus the W5 script on 1,500 whole unseen runs (consecutive seeds claimed after the
    72 h checkpoint, all finished), the 72 h checkpoint against `ckpt_1828683`:
    - Continue = bench +3.0 pp or more with the interval above 0; or unseen outcome cross-entropy better (paired
      run-bootstrap interval below 0) with AUC not lower, and the bench pair at 36.9 % or more.
    - Stalled = outcome cross-entropy not better and bench pair below 37.9 %: then `--root-target tree`, and an
      audit of how samples and labels reach the trainer against the page, before more volume.
    - Otherwise one more pair at 96 h.
- Needs Philipp's typed go (new seeds, change to the live run).

## 5. Outside the replication path

- **P18, Philipp's optional probe** (`--leaf-rollout-lambda`, PR #1203, `[AMBER-DEVIATION]`, evaluation only,
  pre-registered in `leaf_rollout_mix_20261129/PREREG.md`): after today's 21:00 bench, on his typed go. A PASS
  leads to a whole-run bench, not into self-play. If the arms are trimmed (Carbon: copies 0-1 with L0, L50, C256
  first, about 2.5 h instead of 9), the owning thread records that in the PREREG before the run.
- **Parked:** the split-budget bench (Q25, one arm `1024 OOC / 128 combat`), the widening test on the hallway
  snapshots (P15). No decision above depends on them.
- **Still not proposed:** a higher HP weight, a larger fight budget in self-play, more simulations in self-play.

## 6. For Philipp to decide

1. Item 3 (P16) as the rule for a student that passes (b) and then stalls or reaches the teacher.
2. Item 4 (P17) as the configuration and gates of a 1.2M resume, if it comes to that.
3. A new seed range before about 12-02: the block 200,000,000-209,999,999 runs out then in either branch.
4. Nothing to start today. P18 is his own call after 21:00.

## 7. Corrections on the way (for the record)

- 025's header time was 12 min late (pushed 21:33 CET). 025 gave 90k runs per hour for the student; it is about
  53k. 025 offered the teacher's saved window; it no longer exists (026).
- 027 cites the pacing test at `selfplay.py:2636`; on main it is :2749.
- 025's P16 rule ("+2 pp with the interval excluding 0") meant +2.6 pp in fact; restated in 028 and above.
