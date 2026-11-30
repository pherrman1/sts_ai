# Current research status

Last verified: 2026-11-30 for the Amber line (ledger-06 §864–§880). Each active line below carries its own `Verified:` date; archived sections keep the dates of the [former page stamp](research-archive-2026-10.md#former-last-verified-stamp).

This page lists only the **active** research lines, the yearly plan and the routing. Everything that stood here before 2026-11-30 was moved verbatim to three archive pages in this directory:

- [research-archive-2026-10.md](research-archive-2026-10.md): Gen-1 OOC MCTS / CTM / Heart / student_sel lines, mostly October 2026, plus the former "Last verified" stamp;
- [research-archive-2026-09.md](research-archive-2026-09.md): September 2026 Silver / CTM / Lizard / OOC lines;
- [research-closed.md](research-closed.md): the former "Parked lines" and "Closed / rejected lines".

Vendored-Silver research lines are closed by [ADR-0022](../../../decisions/0022-remove-vendored-silver.md); the banner that said so now heads [research-archive-2026-09.md](research-archive-2026-09.md).

## Active lines

### Amber replica, Stage 1: 0.44M student run (§875) — RUNNING

Verified: 2026-11-30 against [ledger-06](../../experiments/ledger-06.md) §864–§880. Facts below are from those
entries; the ledger is authoritative.

- **Line.** Gen-2 Amber-Eye-style batched Gumbel search with a GPU token net, trained by self-play
  (Stage 0 throughput GO in §817; Stage-1 build, live-run engineering and probes in §818–§872). Ledger
  §817–§880 cover this line.
- **Why the student.** The 1.2M Stage-1 net's held-out value heads stalled after checkpoint 1678542
  (11-25 21:00 CET); the later policy gain is generator-proximity bias, not learning (§874). On 2026-11-27 Philipp
  asked to distill the live 1.2M net (128×4) into the 0.44M (64×6) and train it on until the Amber page's 0.44M
  self-play win rate (~55 %); going large to small is an `[AMBER-DEVIATION]` he chose (§875).
- **Run (frozen provenance, §875).** Restarted 2026-11-27 12:31 CET at 64/16 simulations with the §872 kickstart
  fix; resume `ckpt_1837324.pt`; teacher `ckpt_teacher_1828683.pt` (1.2M), kickstart λ 0.5; LR 3e-4 constant;
  `--root-target policy` kept (§864, §876); code at main `0da14b3`, native module from `a4d14b9`. The full flag
  list is §875's `FLAGS_CUR`. Training seeds continue the 140M block, then 200,000,000–209,999,999 (runs out
  about 12-02, §875 amendment).
- **Bench protocol (§875).** 128 simulations, A20, seeds 160,200,000–160,200,999, against the frozen teacher's
  34.9 % (349/1000).
- **Pre-registered gates (§875).** (a) first bench ≥ 24 h after 12:31: student ≥ 20 %. (b) 72 h: student ≥
  teacher − 3 pp on two pooled benches, paired per seed (bar 31.9 %; benches Mon 11-30 15:00 and 21:00 CET per the
  amendment). (c) λ → 0 only at teacher parity on such a paired check. (e) if (a) or (b) fails: recommend resuming
  the 1.2M teacher checkpoint at LR 1e-4 and 64/16 (with §875's withdrawal condition). No other live changes during the gates. Stop target: 55 %
  rolling A20 self-play.
- **Gate amendment (Philipp, 2026-11-30 09:42 CET, §875).** P16 replaces the literal (d) and completes (c):
  `KICKSTART_LAMBDA` 0.5 → 0 in one step at parity or at a plateau (three pooled bench pairs without +2 pp and
  rolling self-play up < 2 pp over the same 36 h), read at 48 h by a fixed rule. P17 is the (e) resume
  configuration (`ckpt_1828683`, 64/16, LR 1e-4, no kickstart, fresh replay ring) with its own 24 h / 72 h
  gates. Every start still needs his typed go.
- **Benches recorded (§875).**

  | bench (CET) | ckpt | h after 12:31 | win % | floor |
  |---|---|---|---|---|
  | 11-27 10:20 | stage-1 student | — | 2.9 | 24.5 |
  | 11-27 15:00 | 1868634 | 2.5 | 12.8 | 32.2 |

  **Open question:** gate (a) was due from 11-28 12:31 CET; the ledger through §880 records no later bench.
- **Findings around the run (1.2M teacher).** Root probe: 64 sims within 2 pp of 256 against 1024, the data
  argument for 64/16 stands (§873). `--root-target policy` shifted P(win) up ~4.8 pp on won and lost runs alike,
  separation unchanged → UNDECIDED (§876). Combat is the 1.2M net's weak part: 20.46 HP lost per Baalorlord
  elite/boss fight vs production Silver 11.60; 1024 instead of 128 simulations saves deaths, not HP (§877).
  Hallway deaths come mostly from the state the run arrives in, not from hallway play (§878, §880). The 0.5 H
  term at Baalorlord's fight starts is undecided by the fixed rule (§879).
- **Negative or no-change probes (defaults kept).** Chance widening C 1.0 / alpha 0.5 (§863), max backup (§866),
  EMA half-life 10 vs 20 (§868), gradient accumulation × LR (§869), heads audit (§871). Built default-off since
  §864: `--root-target` (§864), eval-cache / lazy leaf state (§870); §872 is a kickstart fix. `--max-backup`
  (§865) and `--max-targets` (§867) were removed 2026-11-30 (see
  [selfplay-py-flags.md](../operations/selfplay-py-flags.md#removed-flags)).

## One-year plan (2026-11 to 2027-10)

The ranked plan for the year and its first experiments (X1-X7, each still needing pre-registration and
Philipp's go) are in [research/one-year-roadmap.md](../research/one-year-roadmap.md).

## Current baseline

Use [current-baselines.md](current-baselines.md) as the sole pointer for the
recommended executable configuration and qualified benchmark numbers. Do not
infer a baseline from historical plans, model filenames, or local artifacts.

## Archived sections

Every former top-level section (and each parked or closed line), by its original heading. Defaults that a section reports are still described by its ADR and by [current-baselines.md](current-baselines.md); the archive text is history.

<a id="494-student-as-a-native-ooc-mcts-leaf-opt-in--loses-to-rollout3-at-a20-504"></a><a id="heart-leaf-v1-opt-in--515-offline-gate-fail"></a>
Moved anchors: the §494 student leaf section is now [here](research-archive-2026-10.md#494-student-as-a-native-ooc-mcts-leaf-opt-in--loses-to-rollout3-at-a20-504); the Heart leaf section is now [here](research-archive-2026-10.md#heart-leaf-opt-in--515-validation-and-confirm-gates-fail).

### In [research-archive-2026-10.md](research-archive-2026-10.md)

| Section |
|---|
| [Key rules (§691; flexible keys default since ADR-0063)](research-archive-2026-10.md#key-rules-691-flexible-keys-default-since-adr-0063) |
| [Map-only OOC search (§683; A20 default since ADR-0061)](research-archive-2026-10.md#map-only-ooc-search-683-a20-default-since-adr-0061) |
| [Act-4 combat strength (§681, §682; A20 default "Act 4 strong" since ADR-0060)](research-archive-2026-10.md#act-4-combat-strength-681-682-a20-default-act-4-strong-since-adr-0060) |
| [Same-turn infinity oracle — synthetic feasibility (§671)](research-archive-2026-10.md#same-turn-infinity-oracle--synthetic-feasibility-671) |
| [AlphaZero-style OOC loop: open requirements](research-archive-2026-10.md#alphazero-style-ooc-loop-open-requirements) |
| [AlphaZero-style OOC loop: generation schedule and search re-tuning (plan)](research-archive-2026-10.md#alphazero-style-ooc-loop-generation-schedule-and-search-re-tuning-plan) |
| [Observed Heart-outcome supervision (§497)](research-archive-2026-10.md#observed-heart-outcome-supervision-497) |
| [Arm C rollout-target distillation (§494)](research-archive-2026-10.md#arm-c-rollout-target-distillation-494) |
| [A20 Shield and Spear search gap vs heart1's engine (§528, §530) — closed](research-archive-2026-10.md#a20-shield-and-spear-search-gap-vs-heart1s-engine-528-530--closed) |
| [AZ loop status — gen 2 as prior NOT_SHOWN (§621, 2026-10-22); student_sel stays the OOC prior](research-archive-2026-10.md#az-loop-status--gen-2-as-prior-not_shown-621-2026-10-22-student_sel-stays-the-ooc-prior) |
| [AZ gen-1b value head as the rollout3 end value (opt-in) — §615 A/B NOT_SHOWN, +3.1 pp lean](research-archive-2026-10.md#az-gen-1b-value-head-as-the-rollout3-end-value-opt-in--615-ab-not_shown-31-pp-lean) |
| [OOC value head as a leaf ranker — the ranking-selected head is level with X2-B and its blend beats X2-B offline (§641, §644, §645, §649, 2026-10-23); no online test yet](research-archive-2026-10.md#ooc-value-head-as-a-leaf-ranker--the-ranking-selected-head-is-level-with-x2-b-and-its-blend-beats-x2-b-offline-641-644-645-649-2026-10-23-no-online-test-yet) |
| [OOC leaf level: the search over-prices a death (stage 0, §660, 2026-10-22); the calibrated leaf wins the A/B (§661) and is the A20 default (ADR-0057, 2026-10-23); the leaf-compare metric does not qualify (§663)](research-archive-2026-10.md#ooc-leaf-level-the-search-over-prices-a-death-stage-0-660-2026-10-22-the-calibrated-leaf-wins-the-ab-661-and-is-the-a20-default-adr-0057-2026-10-23-the-leaf-compare-metric-does-not-qualify-663) |
| [Heart leaf (opt-in) — §515 VALIDATION and CONFIRM gates FAIL](research-archive-2026-10.md#heart-leaf-opt-in--515-validation-and-confirm-gates-fail) |
| [Act-4 CTM survival model (A20 default, ADR-0048) — §527 offline FAIL, §534 A20 A/B NOT_SHOWN](research-archive-2026-10.md#act-4-ctm-survival-model-a20-default-adr-0048--527-offline-fail-534-a20-ab-not_shown) |
| [A20 CTM against today's real fights (§670, offline, 2026-10-23) — pessimistic at bosses; a per-fight calibration, A20 default since ADR-0058, does not lose at 512 seeds (§676)](research-archive-2026-10.md#a20-ctm-against-todays-real-fights-670-offline-2026-10-23--pessimistic-at-bosses-a-per-fight-calibration-a20-default-since-adr-0058-does-not-lose-at-512-seeds-676) |
| [A20 CTM HP-head fine-tune (§672, offline; A20 default since ADR-0059, §679) — the same deaths, closer HP after won fights](research-archive-2026-10.md#a20-ctm-hp-head-fine-tune-672-offline-a20-default-since-adr-0059-679--the-same-deaths-closer-hp-after-won-fights) |
| [§494 student as a native OOC MCTS leaf (opt-in) — loses to rollout3 at A20 (§504)](research-archive-2026-10.md#494-student-as-a-native-ooc-mcts-leaf-opt-in--loses-to-rollout3-at-a20-504) |
| [Arm C inside A20 Heart rollouts (§493)](research-archive-2026-10.md#arm-c-inside-a20-heart-rollouts-493) |
| [A20 Heart rollout distillation (§§491–492)](research-archive-2026-10.md#a20-heart-rollout-distillation-491492) |
| [Fair native OOC decision quality (§395)](research-archive-2026-10.md#fair-native-ooc-decision-quality-395) |
| [Live OOC MCTS on vs off (§384) — MCTS loses](research-archive-2026-10.md#live-ooc-mcts-on-vs-off-384--mcts-loses) |
| [Screen-aware OOC leaf value (#379) — offline preparation](research-archive-2026-10.md#screen-aware-ooc-leaf-value-379--offline-preparation) |
| [OOC MCTS tree reuse / rerooting (#339) — closed after measurement](research-archive-2026-10.md#ooc-mcts-tree-reuse--rerooting-339--closed-after-measurement) |
| [OOC MCTS prior guidance at A20 (§532, §557) — max-Q root pick WORSE, temperature 3 not shown in full runs](research-archive-2026-10.md#ooc-mcts-prior-guidance-at-a20-532-557--max-q-root-pick-worse-temperature-3-not-shown-in-full-runs) |
| [OOC MCTS equivalent-outcome merging (#384) — opt-in, inconclusive](research-archive-2026-10.md#ooc-mcts-equivalent-outcome-merging-384--opt-in-inconclusive) |
| [OOC MCTS contextual deck-prior offline qualification](research-archive-2026-10.md#ooc-mcts-contextual-deck-prior-offline-qualification) |
| [OOC 20% gap-stop quality gate](research-archive-2026-10.md#ooc-20-gap-stop-quality-gate) |
| [rollout3 OOC MCTS (§422) — replicated, about 16x CPU, not a default](research-archive-2026-10.md#rollout3-ooc-mcts-422--replicated-about-16x-cpu-not-a-default) |
| [OOC MCTS on the A20 gold decisions (§425) — not shown better than the heuristic](research-archive-2026-10.md#ooc-mcts-on-the-a20-gold-decisions-425--not-shown-better-than-the-heuristic) |
| [A20 rollout-leaf compression (#507) — four early MAP targets measured; compression untested](research-archive-2026-10.md#a20-rollout-leaf-compression-507--four-early-map-targets-measured-compression-untested) |
| [V4 OOC token net at A20 (§419) — keep the A0-trained net](research-archive-2026-10.md#v4-ooc-token-net-at-a20-419--keep-the-a0-trained-net) |
| [Independent branch futures and short-branch labels at A20 (§432)](research-archive-2026-10.md#independent-branch-futures-and-short-branch-labels-at-a20-432) |
| [CTM vs low-sim Silver as a combat model (§408) — forecast accuracy needs a corrected comparison](research-archive-2026-10.md#ctm-vs-low-sim-silver-as-a-combat-model-408--forecast-accuracy-needs-a-corrected-comparison) |

### In [research-archive-2026-09.md](research-archive-2026-09.md)

| Section |
|---|
| [Merged DeepSets CTM Brew-fallback quality confirmation](research-archive-2026-09.md#merged-deepsets-ctm-brew-fallback-quality-confirmation) |
| [Purpose](research-archive-2026-09.md#purpose) |
| [Silver forced-action target and historical regression blocker](research-archive-2026-09.md#silver-forced-action-target-and-historical-regression-blocker) |
| [Silver rollout variance/bias diagnostic](research-archive-2026-09.md#silver-rollout-variancebias-diagnostic) |
| [Silver learned-prefix scale validation (#260)](research-archive-2026-09.md#silver-learned-prefix-scale-validation-260) |
| [Silver policy/value Phase-A cost diagnostic](research-archive-2026-09.md#silver-policyvalue-phase-a-cost-diagnostic) |
| [Silver budget comparison at selected 128k cap](research-archive-2026-09.md#silver-budget-comparison-at-selected-128k-cap) |
| [Silver reuse-cap experiment](research-archive-2026-09.md#silver-reuse-cap-experiment) |
| [Retained-root adaptive Silver search](research-archive-2026-09.md#retained-root-adaptive-silver-search) |
| [Current priority / active line](research-archive-2026-09.md#current-priority--active-line) |
| [Completed recent line](research-archive-2026-09.md#completed-recent-line) |
| [Active Lizard minimal CTM qualification (2026-09-25)](research-archive-2026-09.md#active-lizard-minimal-ctm-qualification-2026-09-25) |

### In [research-closed.md](research-closed.md)

| Section |
|---|
| [Parked lines](research-closed.md#parked-lines) |
| &nbsp;&nbsp;↳ [Semantic OOC confirmation and first frozen scorer](research-closed.md#semantic-ooc-confirmation-and-first-frozen-scorer) |
| &nbsp;&nbsp;↳ [Silver CPU optimization qualification](research-closed.md#silver-cpu-optimization-qualification) |
| &nbsp;&nbsp;↳ [Whole-Act OOC evaluator](research-closed.md#whole-act-ooc-evaluator) |
| &nbsp;&nbsp;↳ [Encounter-marginalized strategic labels](research-closed.md#encounter-marginalized-strategic-labels) |
| &nbsp;&nbsp;↳ [Silver reuse-cap scaling](research-closed.md#silver-reuse-cap-scaling) |
| &nbsp;&nbsp;↳ [Searcher3 belief filtering and rejuvenation](research-closed.md#searcher3-belief-filtering-and-rejuvenation) |
| &nbsp;&nbsp;↳ [Searcher3 particle count](research-closed.md#searcher3-particle-count) |
| [Closed / rejected lines](research-closed.md#closed--rejected-lines) |
| &nbsp;&nbsp;↳ [Explicit K1/H1 OOC action selection](research-closed.md#explicit-k1h1-ooc-action-selection) |
| &nbsp;&nbsp;↳ [Phase-13A counterfactual teacher-strength audit](research-closed.md#phase-13a-counterfactual-teacher-strength-audit) |
| &nbsp;&nbsp;↳ [Silver root allocation and learned action guidance](research-closed.md#silver-root-allocation-and-learned-action-guidance) |
| &nbsp;&nbsp;↳ [Combat leaf/model variants](research-closed.md#combat-leafmodel-variants) |
| &nbsp;&nbsp;↳ [Prior rollout leaf variants](research-closed.md#prior-rollout-leaf-variants) |
| &nbsp;&nbsp;↳ [Silver terminal/value audit](research-closed.md#silver-terminalvalue-audit) |
| &nbsp;&nbsp;↳ [`v_win` terminal-pricing audit](research-closed.md#v_win-terminal-pricing-audit) |
| &nbsp;&nbsp;↳ [`v_win` refresh implementation status (#334)](research-closed.md#v_win-refresh-implementation-status-334) |

## Routing / evidence

- [Current baselines](current-baselines.md) — executable configuration and
  qualified headline measurements.
- Archive pages: [research-archive-2026-10.md](research-archive-2026-10.md), [research-archive-2026-09.md](research-archive-2026-09.md), [research-closed.md](research-closed.md) — former sections of this page, moved verbatim on 2026-11-30.
- [Research graph](../research/README.md) — maintained topic-level conclusions
  and open questions.
- [Experiment ledger](../../../EXPERIMENTS.md) — chronological experiment index
  and shard routing.
- [Evidence directory](../../experiments/evidence/) — retained frozen reports
  and machine-readable evidence.

Policy-quality claims still require paired common seeds and an explicitly
labelled fair or known-RNG regime. Missing provenance remains unknown, and an
artifact path alone does not prove that the artifact exists, loaded, or was
used.
