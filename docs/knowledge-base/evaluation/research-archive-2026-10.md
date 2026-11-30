# Research archive: Gen-1 lines, 2026-10 to 2026-11

Last verified: archived 2026-11-30 (moved, not re-verified); per-section dates are in the [former page stamp](research-archive-2026-10.md#former-last-verified-stamp).

Moved verbatim from [current-research.md](current-research.md) on 2026-11-30 (refactor package D2); results, verdicts and links are unchanged. Headings are the original ones, so words such as "current", "active" or "recent" in them describe the state when each section was last verified, not today. Present status lives only in [current-research.md](current-research.md).

Scope: the Gen-1 (production stack: OOC MCTS, CTM, Heart, student_sel) sections that stood at the top of the page, most of them verified in October 2026. The page stamp that dated them is kept below as it was.

## Former Last verified stamp

The single "Last verified" line of `current-research.md` as it stood before the split (ledger and ADR references unchanged; it covers the sections of all three archive pages):

Last verified: 2026-11-16 for the natural infinite-combo frequency (§811); 2026-10-27 for the flexible-keys default (§691, ADR-0063); 2026-10-24 for the map-only OOC search default (§683, ADR-0061); 2026-10-24 for Act-4 combat strength and the Act-4 strong default (§681, §682, ADR-0060); 2026-10-24 for the A20 CTM HP-head fine-tune as the A20 default (§679, ADR-0059) and the CTM-calibration guard at A20 (§676); 2026-10-23 for synthetic infinity-oracle feasibility (§671); 2026-10-23 for the A20 CTM against real fights (§670) and its calibration as the A20 default (ADR-0058), the stage 1–2 leaf-compare replay (§663) and the M0 leaf calibration as the A20 default (ADR-0057) and the calibrated-leaf (M0) × SR_w1 blend A/B (§661) and the OOC value head's ranking-selected recipe on two more seeds (§649); 2026-10-22 for the OOC leaf's death price (§660); 2026-10-22 for the OOC value head as a leaf ranker (§641), its common-seed recapture (§644) and the retrain on those labels (§645); 2026-10-18 for the Act-4 CTM survival model A/B (§534) and A20 default (ADR-0048); 2026-10-17 for per-category chance widening (§518); 2026-10-17 for the AlphaZero-loop open requirements (potion discard output); 2026-10-17 for A0 Ritual artifact custody, corrected producer growth, coverage pilots and the Ritual refit (§511, §512, §505–§508); 2026-10-17 for the Arm C value fine-tune (§509); 2026-10-17 for the §494 student leaf A20 A/B (§504); 2026-10-17 for the outcome head as a sibling-leaf ranker (§502); 2026-10-17 for the development value-head comparison (§501); 2026-10-17 for development weighting ablation (§500); 2026-10-17 for one-shot observed-outcome holdout and early calibration (§499); 2026-10-17 for observed Heart-outcome value-head fitting (§498); 2026-10-16 for recovered Heart-outcome corpus import and class coverage (§497); 2026-10-16 for the NOT_SHOWN Arm C rollout-policy Heart pilot (§493) and software-fault recovery of the A20 Heart rollout-distillation pilot (§§491–492); 2026-10-14 for conditional leaf target stability (§471, #507); 2026-10-13 for bounded observational leaf capture (#507); 2026-10-13 for OOC MCTS `combo` at A20 (§457) and with the Lizard-capable A20 CTM (§458); 2026-10-12 for the A20 V4 at A0 and V4 margin sweep (§448), the public X2-B as rollout3 win model (§449), deep OOC MCTS with uniform prior and leaf policy (§441), the A20 short-branch label corpus (§445), the rollout3 fresh-seed confirmation (§433) and the CTM cost in rollout3 (§439); 2026-10-11 for Lizard Tail support in the default OOC MCTS CTM (§435), the #401 tree-input audit (§438) and the rollout3 CPU profile (§436) and exact native fallback batching (§437); 2026-10-11 for the rollout3 one-setting variants (§427–§430), independent branch futures and short-branch labels at A20 (§432), OOC MCTS on the A20 gold decisions (§425), rollout3 at 512 simulations (§424) and the Lizard-capable CTM inside rollout3 (§423); 2026-10-10 for the rollout3 OOC MCTS replication (§422); 2026-10-09 for the OOC MCTS root-selection × cpuct screen (§414) and the #418 retrained CTM live A/B (§412); 2026-10-08 for default ascending fallback REMOVE ordering; 2026-10-08 for fair native OOC decision quality (§395) and the blocked boss-relic selection-precision attempt (§398); 2026-10-03 for the #397 v_win information-boundary audit, card domain, history families and derived probabilities and the MLP follow-up (§§371, 373–376, 378); 2026-10-03 for learned Silver stopping (§370, v2 §372, v3 live §377); 2026-10-02 for the #400 Silver search-parameter screen (§369); 2026-10-01 for A3 offline v_win model tooling; 2026-09-28 for OOC MCTS equivalent-outcome merging (§367);
2026-09-27 for the active-Lizard fresh native Stage-C
qualification, valid DeepSets/Brew integration canary, Gate 2 provenance-bound
promotion, and default-stack plumbing; 2026-09-26 for the current-main
teacher-transfer gate, frozen Stage-C plan and checkpoint recovery, and the
closed OOC MCTS reroot-opportunity measurement;
2026-09-25 for the active Lizard frozen q/r qualification (§381), the OOC
contextual semantic-prior offline qualification,
the `v_win` terminal-pricing post-review additions,
the corrected Silver rollout-cost protocol and default-off status, and correction
review of the merged DeepSets Brew-fallback quality-confirmation preparation;
2026-09-24 for the experimental DeepSets Brew-fallback mechanism/timing smoke;
2026-09-23 for the frozen Silver prior online gameplay screen;
2026-09-21 for the complete frozen Silver internal-node FPU cohort and local 80-source learned-prefix scale validation;
2026-09-20 for the tactical-prefix Silver oracle headroom screen
and contextual first-action Silver selector headroom/policy screen; 2026-09-19 for forced-action historical artifact recovery and
the PR #247 evaluator preflight; 2026-09-18 for the OOC 20% gap-stop quality
gate and frozen
six-arm Silver root-mechanism replay;
2026-09-17 for shared transition-encoder historical chronology,
staged retained-root adaptive Silver N32 scalar sweep and N16 Pareto held-out inspection;
2026-09-16 for retained-root adaptive Silver deployment-gate N32,
final near-full support/native qualification,
paired old/new-V2 OOC MCTS gameplay, and shared transition-encoder distillation;
2026-09-14 for exact supported-v1 RNG continuation
and the stochastic signed-HP distribution, expanded-support offline composition,
and fresh64 fixed10000 live MCTS gate;
2026-09-13 for the Phase-2 stochastic persistent-state support
audit and the corrected whole-combat transition model rerun after independent
review;
other sections retain their prior verification and linked evidence.

## Key rules (§691; flexible keys default since ADR-0063)

1,024 paired A20 seeds, student_sel alone: flexible keys (Sapphire and Ruby by policy, Emerald route mask) kill the
Heart in 26.8% of runs vs 20.7% under ADR-0041's forced keys, +6.05 pp [+3.42, +8.59]; Act 4 +7.6 pp. The gain enters
at the Act-1 chest, where student_sel usually keeps the relic instead of the Sapphire. Made the default by Philipp's
call ([ADR-0063](../../../decisions/0063-flexible-heart-keys-default.md); `STS_KEY_*=first` restores ADR-0041).

## Map-only OOC search (§683; A20 default since ADR-0061)

1,024 paired A20 seeds (Act 4 under the learned stop): OOC MCTS only at map roots, all at full budget, reaches Act 4
+4.8 pp [+2.3, +7.3] more often than student_sel behind the rule chain; today's all-screen search does not beat it
(Heart −1.4 pp [−4.0, +1.4]). The gain sits in act-1/2 map choices; arrivals convert weakly into kills (+1.4 pp, n.s.).
Philipp made map-only search the A20 default together with Act 4 strong, without an A/B
([ADR-0061](../../../decisions/0061-ooc-map-only-search-a20.md); `STS_OOC_MCTS_SCREENS=all` restores every screen).
Since 2026-11-01 those map roots search 1,024 simulations instead of 4,096 (§741 SPRT NOT_WORSE: Heart +0.65 pp
[−0.98, +2.34], −75% map simulations; final floor −0.64, act-1 deaths +1.2 pp;
[ADR-0065](../../../decisions/0065-a20-map-root-sims-1024.md); `STS_OOC_MCTS_FULL_ROOT_SIMS=0` restores 4,096).
Since 2026-11-04 such a root stops at 128/256/512 simulations once the prior argmax holds 90% of the visits (§753
NOT_WORSE: Heart −0.07 pp [−0.59, +0.46], 0.38x map simulations;
[ADR-0066](../../../decisions/0066-a20-map-root-prior-share-stop.md); `STS_OOC_MCTS_PRIOR_SHARE_STOP=0` restores).

## Act-4 combat strength (§681, §682; A20 default "Act 4 strong" since ADR-0060)

Replays of 128 Shield and Spear (S&S) and 128 Heart entry states from the §676 guard, 8 copies each:
- S&S: prior playouts at 10k lose 4.5 HP less than production's greedy playouts [+3.1, +5.9]; budget alone saves about
  1 HP, a raised node cap nothing.
- Heart: 40k with prior playouts and the tree-reuse cap at 262,144 wins +2.4 pp [+0.6, +4.2] over production 10k
  (63.2% vs 60.9%); at the 32,768 cap 40k gained +0.9 pp (the tree was dropped at ~30% of reroots).
- Decks: 15 of 128 Heart decks lose every fight in every cell; under production 67 of 128 are mixed (coin flips).
- Philipp adopted both stronger settings as the A20 default without a run-level A/B (ADR-0060; `STS_SILVER_ACT4_STRONG=0`
  restores the learned stop). A Heart fight now costs about 4 min CPU instead of about 1.

## Same-turn infinity oracle — synthetic feasibility (§671)

A standalone research utility detects bounded same-turn card cycles and certifies
only real simulator victories. The Dropkick, near miss, stall, phase-break and
budget fixtures pass; no production/default/model path changed. Existing archived
wire roots reconstruct, but the eight sampled information-set roots are outside
v0's concrete-state support. This establishes synthetic correctness, not natural
frequency or broad recall. [Design, limits and raw evidence](../../experiments/evidence/combat_infinity_oracle_20261023/REPORT.md).

Independent review's two corrections are applied: damaging recurrences are
PRODUCTIVE_CYCLE_CANDIDATE (not known infinites), and the oracle fails closed
outside Ironclad/red-color-domain roots with proven no-Shard provenance.

**Natural frequency (§811, #1054 stage 0, 2026-11-16).** On every turn start of 128 replayed §775 G16 + mb4 games
(natural-root mode): 1 run with a certified infinite (0.8%, Wilson 95% [0.1%, 4.3%]; Sundial + Pommel Strike vs The
Champ, which the search played too), 2 with a certified infinite or candidate (1.6%, [0.4%, 5.5%]); no Heart fight
and none of the 80 lost fights shows a damaging loop (one won Heart fight has a STALL_LOOP turn); all 18 fights with a 25+ card turn were won. Stages 1-2 (Silver proven
win, PPO infinite head) are not justified under the current policy. [Evidence](../../experiments/evidence/infinite_combo_freq_20261115/README.md).
Qualify realistic recall and public-state handling before any natural-root
annotation; the current shuffle quotient also excludes exhausted-down decks.
No infinity reward, model head, AZ annotation or OOC integration follows from
this result.

## AlphaZero-style OOC loop: open requirements

Recorded 2026-10-17 at Philipp's request ("write down that this is something we'll need to fix in
the alpha zero loop"). The loop and its target form are fixed by
[ADR-0043](../../../decisions/0043-az-loop-gumbel-policy-target.md).

- **Potion discard has no policy output.** heart1 has no discard action, so neither has student C
  (`mapPriorLogits` puts reward/shop discards at heart1's lowest logit; heart1full nodes whose
  heart1 scoring fails stay uniform). The policy-target capture (`heartoutcomegen ... policy`,
  #601) records discard candidates with `heart1Map: "discard_potion"` and no heart1 token. The
  loop's network needs a discard output trained from those rows; rows where search chose or
  scored a discard must be kept, not dropped as unmappable. Until then,
  `STS_OOC_MCTS_POTION_KEEP_PRIOR=1` (research option, default off) is a hand-set stopgap prior
  from ADR-0039 keep values; see
  [out-of-combat.md](../architecture/out-of-combat.md) (potion pickup).

## AlphaZero-style OOC loop: generation schedule and search re-tuning (plan)

Agreed with Philipp 2026-10-21 13:39Z ("Yes write these things into the plan"). This applies from gen 3. The gen-2
paired A/B (`../../experiments/evidence/az_gen2_ab_20261021/PREREG.md`) runs as planned first: gen 1b showed no
online gain (§589), so one real gain should be seen before generations run without a per-generation test.

### Generations: every game is training data, a full test only every third generation
- **Why not gate each generation.** A realistic gain per generation is about 1 pp. A paired A20 A/B detects about
  4 pp at 1,024 seeds and 2.8 pp at 2,048 (80% power; from gen 1b's A/B, where 20.9% of seeds were discordant). A
  per-generation gate would mostly read NOT_SHOWN and still cost as much as the generation. AlphaZero itself dropped
  AlphaGo Zero's per-generation evaluation gate. AlphaGo Zero's gate had used 400 games at 55%.
- **Each generation's self-play is a paired block.** About 1,000–1,500 fresh seeds per generation. Each seed is
  played by the newest net and by the last tested net, with the same exploration settings in both arms
  (`STS_OOC_MCTS_ROOT_NOISE`, `STS_OOC_MCTS_PLAY_SAMPLE`, #741). Both arms' rows train the next generation; gen 2
  already trained on both arms of gen 1b's A/B. Seed folds stay as in gen 2: validation `seed % 8 == 7`, selection
  `== 6`, with both arms of a seed in the same fold.
- **Free signals per block.** Each block reports:
  - the paired Heart-kill difference;
  - floor reached, a lower-variance secondary: every run contributes, not only the ~21% discordant seeds.
  Within one block these only catch a collapse. A block whose newest arm is clearly worse (McNemar p < 0.05) stops
  the loop for a look.
- **Every third generation, a real test.** Pool the paired evidence of the blocks since the last tested net, or run
  one dedicated paired A/B of the newest net against the last tested net, pre-registered with its seed count. Its
  games are training data too.
- **Each new A/B needs a fresh seed block.** Once a seed's games are training data, that seed never judges a later
  net.
- **The offline gate stays per generation** and costs minutes:
  - selection-fold KL(π' ‖ net) below the previous net's;
  - value BCE below the constant guess;
  - native parity of the export.
- **Risk accepted.** Up to two generations of compute can go to a net that is no better, as happened with gen 1b.
  The per-block collapse check and the third-generation test bound that.

### Search settings: re-tune them on a schedule, separately from the net
The OOC search was tuned against student_sel and the X2-B leaf. Several of its parts depend on the net and can go
stale as the net changes.
- **Depends on the prior's shape** (student_sel today: median top prior 0.993, prior argmax executed 90.5%):
  - cpuct and prior temperature;
  - progressive widening (`WIDEN_K`, `WIDEN_ALPHA`);
  - root selection, visits vs Q (Q lost twice under student_sel, §414, §532).
- **Depends on the value scale:**
  - the learned OOC stop, which was trained on X2-B's scale. It must be retrained when the leaf or the root
    temperature changes; it refuses a temperature other than 1.
  - Q-based root selection, once a learned value replaces X2-B as the leaf.
  - The value-leaf A/B (gen-1b value head as the rollout3 end value) is the first test of that switch.
- **Depends mostly on the game:**
  - rollout depth (`LEAF_COMBATS`);
  - the Silver budgets of imagined fights.
  - Re-check these only when combat models change.
- **Drift monitors, read every generation from the capture rows:**
  - the fraction of searched roots where the search's move differs from the prior's argmax;
  - the early-stop rate and the mean sims at stop;
  - root visit entropy and Q spread;
  - prior top-1 against π' on the selection fold.
  The thresholds are set when the gen-3 block is frozen. A monitor that crosses its threshold queues the dependent
  settings for re-tuning.
- **Re-tuning happens at the third-generation checkpoint, with the net fixed.**
  1. **Offline screen first.** Take a few thousand stored root states and run one high-budget reference search per
     state (≥ 4× the deployed sims). Score each candidate setting by how close its root distribution and chosen move
     come to the reference, per unit of CPU. CPU only, no games.
  2. **Then online, at most one or two survivors**, as a third arm in the next paired block: same net, new setting.
     Its games stay training data.
  3. **Order by expected effect:** leaf evaluation, then cpuct/temperature, the stop rule, widening, and rollout depth.
- **Never test a search change and a net change in the same arm.** A search change also changes the training targets
  (π' and z). That is expected in an AlphaZero loop, but the A/B must still be able to attribute a gain.
- **Data-generation config vs deploy config.** Data generation wants good targets: exploration on, full budget on
  recorded roots. Only full-budget roots become policy rows today (8.4k of 8.5k per arm in gen 1b's A/B), so the
  1024 fast-root cap does not touch targets. Deployment wants strength per CPU: greedy, early stop, cap. Gates are
  read on the deploy config.
- **Search provenance belongs in every capture row.** The `.env` per run already records the full config, and rows
  carry `root.fullBudget` and `root.fastRootCap`. A config hash per row would let training mix or down-weight rows
  from older search configs. This is not built yet.

## Observed Heart-outcome supervision (§497)

The recovered native Claude delivery has passed independent import/seal review:
**TRAIN_VALIDATION_READY**. Exactly 49 accepted deliveries cover 1,800 planned
sources (41 original workers plus 8 replacement halves for lost 7/8/27/34).
TRAIN has 126 Heart wins/954 losses across 1,080 runs; VALIDATION has 47/313 across
360 runs. All 228,146 actual public state records in these 1,440 development runs
pass framing, schema, provenance, Arm C runtime and real-driver trace checks.
The unchanged TRAIN 20/20 and VALIDATION 5/5 class gates pass.

§499 has now opened all 49 accepted TEST archives exactly once, after independent
source/design and exact-freeze approval. All 360 TEST sources and 55,718 actual
observations pass deep receipt/trace/schema/model-use/activation-clock/support
checks: 43 Heart wins, 317 losses. The four superseded partial archives remain
opaque. All 53 archive bytes remain unchanged. The never-merge transport branch
`claude/heart-outcome-data` at `e3b649c` remains separate from main. §497/498
closed-TEST statements are preserved historical snapshots, not current custody.

The teacher remains fixed exact 10k Silver, Arm C prior+rollout and calibrated
A20 CTM/public X2-B-guided search; outcome labels are actual Heart results.

§498 fitted a 4,225-parameter 64 → 64 ReLU → 1 probability head on the frozen original
Arm C pooled representation. **VALIDATION_ONLY**, positive against the TRAIN
win-rate constant: BCE 0.350551 vs 0.388347, Brier 0.103368 vs 0.113704, AUROC 0.7153.
Two fixed 2,000-update initializations completed; validation selected init 1/step 300.
All 79 original tensors, validation pooled features and policy logits remain
bitwise equal. V1's unsupported deterministic CUDA sampler failed before any
optimizer update/score; v2 prospectively repaired CPU sampling and reused only
its exact bound feature cache. Independent source/design and result reviews PASS.

§499 exact verdict: **HOLDOUT_SIGNAL_CALIBRATION_NOT_SHOWN**. The frozen head
passes the preregistered source-balanced aggregate signal criterion on unseen
runs: BCE 0.327599 vs 0.365854, Brier 0.095877 vs 0.105185, AUROC 0.7311; both paired
source-bootstrap upper bounds for model-minus-constant are below 0. Visitation-
weighted diagnostics also improve. No model/normalization/candidate changed.

The three fixed source-uniform early landmarks all fail the marginal mean-bias
interval-within ±5 pp gate. At start, mean prediction 7.19% vs 11.94% observed Heart
outcomes; Act 1 floor≥8 gives 7.15% vs 12.01%; floor≥16 gives 6.11% vs 12.61%. Start
and floor 8 ranking is near chance (AUC 0.519/0.516); proper losses there are worse
than the frozen constant. No native leaf, gameplay/speed, conditional calibration,
RL or promotion is qualified. The current TEST is consumed and must not be used
to select/regrade a revised candidate.

§500 tested the weighting hypothesis on the existing TRAIN/VALIDATION cache:
two fixed initializations per arm, unchanged normalization/architecture/policy,
equal-source vs equal-state sampling, and common validation visitation-BCE
selection. **VALIDATION_WEIGHTING_NOT_SHOWN**. Equal-state weighting improves
validation visitation BCE 0.462407 → 0.453411 and Brier 0.143088 → 0.141157;
start bias improves −4.80 → −1.09 pp, and Act 1 floor≥8 −3.83 → −2.32 pp.
But floor≥16 bias worsens −1.03 → −4.18 pp, failing the fixed requirement that
all three absolute point biases improve. Only start passes the treatment's
descriptive marginal ±5 pp interval gate. Independent source/design and exact
result/custody reviews PASS. The retrained control uses the same common selection
rule as treatment; it is not §498's immutable selected head.

This is reused-validation development evidence, not new holdout qualification.
Inverse future-length weighting may contribute to some early mismatch, but its
removal does not uniformly fix it; representation, source count and checkpoint
selection remain alternatives. A separately specified loss giving explicit weight
to early reached states could be tested on development data; any changed candidate
needs fresh prospective holdout evidence. The consumed TEST is excluded from §500.
Stop before native integration; no RL, policy/trunk update or default change.

§501 compared fixed development arms on the same cache (pre-registered,
reused VALIDATION). Adding 37 public scalars/counts (HP, gold, keys, boss, act,
screen, deck/relic/potion counts) to the pooled Arm C features improves
validation visitation BCE 0.45341 → 0.42983 [−0.0414, −0.0062] and AUROC
0.669 → 0.725: **REPRESENTATION_LOSS_SIGNAL**. The block alone is not
distinguishable from the pooled features. The Arm C value input is a mean over
all tokens, which cannot carry set sizes directly; relic counters, act, battle
encounter and memory slots are not encoder inputs. Doubling act-1 state weight
makes early biases worse (NOT_SHOWN). Validation BCE falls from 135 to about 540
TRAIN sources; 540 → 1,080 is unresolved. Early-landmark ranking stays near
chance in every arm, and none of this qualifies a search leaf (§502 sibling
ranking is the binding gap).

§502 applied the §498 head to the §494 sibling leaves (777 TRAIN+VALIDATION groups,
64-rollout mean targets, no seeds or fits): concordance 0.527 vs X2-B 0.601 and one
rollout3 0.565; head − X2-B −0.074 [−0.097, −0.048]; near chance on act 1 (0.504) and
card rewards (0.506), ahead only on map screens. The four §501 development heads score
0.507–0.530, including pooled+public at 0.521. **HEAD_RANKS_WORSE_THAN_X2B**: no outcome
head is a leaf candidate; within-sibling discrimination, not marginal calibration, is the
gap. `one_combat heart1score` exports the pooled vector, and the native student plus head
reproduces §498 per-source validation means to 3.9e-9, so the public-record encoding
matches natively; parity with live search states beyond public records is still open.
`tools/outcome_head_sibling_check.py` scores further head JSON files the same way.

§509 fine-tuned the whole Arm C network (trunk and its never-trained value head) on the
outcomes, with a KL guard on the policy and a pairwise ranking loss on sibling 64-rollout
means, on §497 and then §497 + round-2 (§503) TRAIN. **NOT_SHOWN**: checkpoints selected by
VALIDATION BCE reach 0.418 (combined; 0.435 on §497 VALIDATION, below the frozen-trunk 0.453)
but rank round-2 VALIDATION siblings at 0.566–0.580 vs X2-B 0.633. Outcome BCE overfits after
about one pass while ranking keeps improving; the combined ranking-weight-2 fit reaches 0.648
at its last step with BCE worse than the constant (descriptive, VALIDATION-selected, no
bootstrap). Policy top-1 agreement stays 0.97–0.98. A ranking-selected candidate would need a
new frozen protocol and the sealed round-2 CONFIRM.

The original encoder ignores public battle/memory extras; counterfactual leaf
support remains unqualified. Recovery/one-way-export
and unverified cross-CPU byte parity limitations remain explicit. Prior §491–496
verdicts are unchanged.

[Import evidence](../../experiments/evidence/heart_outcome_import_20261016/REPORT.md),
[value-head evidence](../../experiments/evidence/heart_outcome_value_20261017/REPORT.md),
[one-shot holdout evidence](../../experiments/evidence/heart_outcome_holdout_20261017/REPORT.md),
[weighting evidence](../../experiments/evidence/heart_outcome_weighting_20261017/REPORT.md),
[sibling-ranking evidence](../../experiments/evidence/outcome_head_sibling_rank_20261017/REPORT.md),
[value fine-tune evidence](../../experiments/evidence/arm_c_value_finetune_20261017/REPORT.md).

## Arm C rollout-target distillation (§494)

The fresh native-session continuation **completed collection, fit and one-shot TEST: NOT_SHOWN**
(student vs X2-B on TEST: concordance 0.656 vs 0.630, regret 0.0171 vs 0.0194, 6.8x cheaper
than one rollout3, but the regret-improvement bootstrap [−0.0016, +0.0080] includes zero; no
promotion; ledger §494 "Fit and one-shot TEST"):
seeds `110164000..063` (40/8/16), 3600s/source and one six-hour deadline; qualification
canaries `110163994/995` passed and were independently reviewed. The Codex preflight
(blocked on export and capacity) is in the
[preflight evidence](../../experiments/evidence/arm_c_native_preflight_20261016/REPORT.md).
The old `110163xxx` cohort must not be resumed or pooled.
The initial Codex-only preflight exposed four CPU-equivalents and32GiB, with
unknown session lifetime and no available artifact-publication tool. That route
was blocked; the project's hosted threads subsequently supplied the qualified
capacity and project-share transport used by the completed campaign.
The [local review](../../experiments/evidence/arm_c_native_preflight_review_20261016/REPORT.md)
records preparation corrections and verifies the old local stop receipts.
The project's hosted cloud threads (4 vCPU/15 GiB each, mixed Intel/AMD CPUs) rebuild
the original producer byte-identically (`86a7569f…`), score the synthetic record
identically to the Codex AMD build, and passed a cross-container 300 MiB export round
trip through the project share; see the
[native campaign qualification](../../experiments/evidence/arm_c_native_campaign_20261016/QUALIFICATION.md).
`tools/heart_distill_native_worker.py` adds bundle, deadline, canary and fixed-shard
worker execution (rerun-once on lost attempts). After independent review and canary
review, **collection completed 64/64 sources** (all rc 0, attempt 1, one CPU model;
TRAIN 663 / VALIDATION 114 groups); raw corpus and sealed TEST are on the project
share; see the
[collection report](../../experiments/evidence/arm_c_native_campaign_20261016/REPORT.md).
`tools/heart_distill_native_fit.py` fit the unchanged six-fit grid once on Philipp's GPU and ran
TEST once on the collection CPU model behind a global latch.

A separately authorized continuation uses the exact frozen Arm C for both tree
priors and rollout decisions. The [prospective protocol](../../experiments/evidence/arm_c_rollout_distill_20261016/PROTOCOL.md)
keeps the six-fit public-record student grid and X2-B decision/cost gates, but
collects fresh source-disjoint targets under the new rollout policy. §491/492
V4 targets and §493 gameplay outcomes are excluded. Repeated-label child counters
verify actual C use; independently reviewed observational canaries precede the
64-source 40/8/16 split and one-shot TEST. The completed result above did not
qualify the student. Arm C is the chosen research teacher; §493's NOT_SHOWN verdict and production
defaults remain unchanged. No RL loop or automatic student deployment follows.
The completed corpus is permanently sealed against another TEST dispatch by
manifest/result identity. Retry recovery refuses unknown ownership and live
producer groups; workers require the reviewed CPU/canary pair before dispatch.
See [campaign guard operations](../operations/ooc-label-pipeline.md#arm-c-native-campaign-guards).
No further experiment or native integration is authorized by these guard repairs.

## A20 Shield and Spear search gap vs heart1's engine (§528, §530) — closed

**Closed (2026-10-18, Philipp).** On the 32 recorded A20 Shield-and-Spear entry states our Silver search lost about 7 HP
more per fight than heart1's engine at the §528 commit. Ruled out: monster code, evaluation, budget, rollout table,
tree reuse, two rollouts per leaf, three facing changes in the rollout, and draw-pile sampling (same information-set
code and chance constants as heart1; the fair root view audited correct). On current main the gap is −3.5 HP
[−8.0, +0.8], not shown; a full-information root loses 2.9 HP less (−2.9 [−5.6, +0.0]). Reopen only with a new
mechanism. What remains is the entry state (deck, lower max HP) from OOC play, which accounts for about half of the
Shield and Spear excess and the max-HP deficit (A20 loss audit F1,
`/mnt/project-files/audit-2026-10-17/a20-loss-analysis.md`).

## AZ loop status — gen 2 as prior NOT_SHOWN (§621, 2026-10-22); student_sel stays the OOC prior

Gen 2 (student_sel fine-tuned on all 2,688 runs of gen 0 and both gen-1b A/B arms, offline selection KL 0.0554 vs
student_sel 0.103) vs student_sel on 1,024 paired A20 seeds: Heart kills 21.5% vs 20.9% (+0.6 pp [−2.2, +3.3], p 0.73)
at 1.01× wall, below the +1.0 pp extension trigger. Both arms' rows join the gen-3 window. Runs averaged ~775 s (half of
gen 1b's) with the 2026-10-21 speed defaults. Offline value-head work (teacher distillation, search-value targets,
monotonicity) moved to the "Value head research" thread; the gen-3 exploration block is drafted in
`docs/experiments/evidence/az_gen3_explore_20261022/PLAN.md` (root noise + early-floor play sampling, #741 flags).
The exploration block ran 2026-10-22 (§640, 1,024 A20 runs, student_sel): 15.7% Heart kills vs 20.9% greedy, the
played move left the most-visited one at 22.7% of floor-0..6 roots, root noise doubled prior overrides (13.0% vs 6.6%).
Gen-3 training should keep its policy rows and down-weight its value rows.
Gen-3 prior training (§643, offline, 2026-10-22) on all 5,760 AZ runs beat both gen-2 nets in selection KL (0.0506 vs
0.0525 / 0.0547). But it changes student_sel's top choice at only ~3% of validation roots, and 70% of those are the same
moves gen 2 picks (gen 2 was NOT_SHOWN). The search already plays about half of those moves; at the rest its own q
prefers student_sel's move. No A/B recommended; prior-only generations wait for an evaluation (leaf) change
([result](../../experiments/evidence/az_gen3_train_20261022/RESULT.md)).

### Earlier: gen 1b as prior NOT_SHOWN (§589)

Gen 1b (student_sel fine-tuned on gen 0's Gumbel π' targets and Heart-kill value, §573) replaced student_sel as OOC
prior and rollout net inside gen 0's search stack. On 512 paired A20 seeds it killed the Heart 22.3% vs 23.2%
(−1.0 pp [−4.9, +3.0], McNemar p 0.70) at 1.04× wall: NOT_SHOWN. Both arms captured policy rows (≈34k searched roots
each), which with gen 0 form the gen-2 training window. Self-play exploration flags exist for gen-2 data runs
(`STS_OOC_MCTS_ROOT_NOISE`, `STS_OOC_MCTS_PLAY_SAMPLE`, #741, off by default).

## AZ gen-1b value head as the rollout3 end value (opt-in) — §615 A/B NOT_SHOWN, +3.1 pp lean

`STS_OOC_MCTS_LEAF_HEART1_VALUE=<weights.bin>` (default unset) ends each rollout3 leaf in sigmoid(value head) of the
given heart1-format weights instead of X2-B; rollouts and prior are unchanged. Offline on unseen §494/§503 data, gen 1b's
head ranks sibling leaves worse than X2-B (concordance 0.547 vs 0.633 on 11,493 round-2 groups; better only on map
parents) and predicts the run's Heart kill about as well (AUC 0.710 vs 0.694, CI includes 0; Act 1 weaker) (§577).
Online, in gen 0's search stack with the learned OOC stop off, 512 paired A20 seeds: Heart kills 24.0% vs 20.9%
(+3.1 pp [−1.0, +7.2], McNemar p 0.16) at 1.07× wall: NOT_SHOWN. No act-1 penalty (9.8% vs 9.4%), unlike §522. X2-B
stays the leaf value. The search overrode the prior less often with the value leaf (2,302 vs 3,043 roots), consistent
with its compressed Q scale ([result](../../experiments/evidence/az_gen1b_value_leaf_ab_20261020/RESULT.md),
[offline](../../experiments/evidence/az_gen1b_value_leaf_ab_20261020/OFFLINE.md)).

## OOC value head as a leaf ranker — the ranking-selected head is level with X2-B and its blend beats X2-B offline (§641, §644, §645, §649, 2026-10-23); no online test yet

Offline only, on round-2 sibling groups (§503; targets are 64-rollout3 means, so they end in X2-B). The metric is the
§577 sibling concordance on round-2 VALIDATION, where X2-B scores 0.633.
- **Earlier heads:** they ranked siblings at about 0.55. Fixing their slopes did not help (§622).
- **Blend flag:** `STS_OOC_MCTS_LEAF_HEART1_VALUE_WEIGHT=w` (§636, default off) blends w·logit(head) into X2-B's logit
  at rollout3 ends.
- **Sibling-ranking loss:** a RankNet loss over round-2 TRAIN sibling groups, added to the M0.3 recipe.
  - At weight 1 the head alone reaches 0.644, 0.645 and 0.618 over three seeds (mean 0.636): level with X2-B, not
    above it (the CI includes 0). The third seed was stopped early by the value-only selection.
  - Its blend is +0.032 to +0.040 over X2-B for every seed (seed 0: 0.673, +0.040 [+0.030, +0.049]).
  - Weights 0.1 and 0.3 reach 0.586 (just above the 0.585 bar) and 0.613.
  - Auxiliary outcome heads give no ranking gain.
  - The weight costs monotonicity (gold +50 is valued higher in only 65–84 % of cases over the seeds, vs 94 %; max
    HP +5 in 42–54 %, vs 67 %) and calibration (leaf BCE against the run's Heart kill 0.47–0.50, about a constant's
    0.475 or worse).
- **Label noise:** a perfect evaluator would reach about 0.84 on round 2 (#812's model). §644 corrects §641's 0.81,
  whose inflation counted rows with equal X2-B values as one public state; most of them differ publicly.
- **Common-seed recapture (§644, 320 new A20 sources):**
  - With `STS_OOC_SIBLING_COMMON_SEEDS` (§639, default off), 32 repeats carry as little stream noise in sibling
    differences as about 89 independent ones. Hidden state is small (2–4 % of a row's stream variance); the ceiling
    is 0.80–0.87.
  - On its VALIDATION, X2-B ranks siblings at 0.664. The SR_w1 head alone is below it (0.645, −0.019
    [−0.031, −0.008]). Its blend still gains +0.026 [+0.020, +0.032] (+0.018 to +0.026 over the three seeds).
  - The evidence README lists lessons for future label captures.
- **Retrain on the common-seed labels (§645):** both pre-registered arms FAIL.
  - The head alone reaches 0.640 on the recapture's labels and 0.649 with round 2's added, level with SR_w1. So
    cleaner labels did not lift it.
  - The value objective stops training while the holdout ranking still rises.
  - The ranking-selected epoch of the mixed run (exploratory, one seed) is level with X2-B alone (0.660). Its blend
    scores 0.703, +0.014 [+0.009, +0.019] over SR_w1's.
- **Ranking-selected recipe, seeds 1–2 (§649):** REPLICATED under a pre-registered rule.
  - The recipe trains SR_crn_r2 for 20 epochs and keeps the epoch with the best holdout ranking, with selection-fold
    BCE ≤ 0.570.
  - Both seeds' blends beat SR_w1's: +0.013 [+0.008, +0.019] and +0.014 [+0.009, +0.020]. Alone they score 0.663
    and 0.667, level with X2-B.
  - The epochs a value-based stop would have kept gain nothing, so the gain needs the longer training.
- **Status:** X2-B stays the leaf. The online candidate is now seed 2's epoch-20 blend (w 0.10, data branch
  `gen2/value-sr-crn/weights/SR_crn_r2_s2_ep20/student.bin`) instead of SR_w1's. All of this is offline, and in §504
  and §615 offline concordance and online play disagreed in direction. An online test needs Philipp's go
  ([evidence](../../experiments/evidence/value_sibling_rank_20261022/README.md),
  [recapture](../../experiments/evidence/ooc_sibling_crn_capture_20261022/README.md),
  [retrain](../../experiments/evidence/value_sr_crn_20261022/README.md),
  [seeds](../../experiments/evidence/value_sr_crn_seeds_20261022/README.md)).
- **Ranking vs value (§715, 2026-10-28):** search reads the leaf only at map roots (ADR-0061). It uses the leaf as
  the rollout3 endpoint value, averaged with 0/1 terminals and read by PUCT and the learned stop in probability units,
  so level and scale of differences matter. A sibling-ranking loss pins neither.
  - At map roots every SR head and blend is within about 0.01–0.02 of X2-B with M0, with no demonstrated gain (all CIs include 0). The blend
    gains (+0.045) are on screens production does not search.
  - The heads' sibling differences are 5.5–6× over-dispersed (slope 0.16–0.18; X2-B with M0 0.57). Their level matches M0-ended
    labels; the blend sits on raw X2-B's level, so a blend arm needs an explicit `STS_OOC_MCTS_LEAF_CALIBRATION`.
  - In-training selection BCE tracks level drift; AUC is flat (0.760–0.772 from epoch 6).
  - Recommendation: no ranking-only training and no further ranking-loss tuning. If the head is pursued, use a
    calibration-invariant epoch guard and a scale-carrying pairwise loss on M0-ended labels, judged at map roots
    ([evidence](../../experiments/evidence/sr_ranking_vs_value_20261028/README.md)).

## OOC leaf level: the search over-prices a death (stage 0, §660, 2026-10-22); the calibrated leaf wins the A/B (§661) and is the A20 default (ADR-0057, 2026-10-23); the leaf-compare metric does not qualify (§663)

A rollout3 leaf scores a death 0, a Heart kill 1 and a surviving end X2-B, whose level is far above the Heart rate
(decision roots: 0.75 vs 0.22 in act 1, 0.91 vs 0.38 in act 3). Calibrated against the run's Heart kill
(σ(a_act + b · logit X2-B), b ≈ 1.05; the held-out check passes), the search over-prices a death 3.3× in act 1, 4.0×
in act 2 and 7.7× in act 3. Offline on §644's capture:
- A per-act calibrated leaf (M0, `STS_OOC_MCTS_LEAF_CALIBRATION`; the A20 default since ADR-0057) would change about
  7% of root picks, three quarters of them toward the sibling that dies more often in rollouts.
- Predicted Heart kills per run: +1.8 pp if the calibration holds between siblings, −6.1 pp if today's price is right.
- The shortcut M0′ (survivors on X2-B's scale, a death worth a per-act constant) inverts at the act 3 → 4 border.

**2×2 A/B** (M0 × the SR_w1 blend at w 0.1, learned OOC stop on, 1,024 paired seeds, §661):
- Heart kills: A 23.2%, M 24.6%, S 21.9%, MS 24.8%.
- **M0 main effect +2.15 pp [+0.10, +4.25], IMPROVED**, close to stage 0's +1.8 pp. The blend main effect is −0.6 pp
  (NOT_SHOWN).
- Under M0, deaths move from act 3 to acts 1–2 and Act 4 is won more often (60.7% vs 57.1% of arrivals).
- M0 also leans the search on the prior: fewer picks off the prior's argmax, and the learned OOC stop fires earlier.
  The A/B cannot separate that from the death price.
- Wall: M 0.95×, MS 1.04× of A.
- The learned OOC stop stays valid on M0's scale (offline check: at p ≥ 0.99, 99.8% same action as the full search
  vs 99.6% under X2-B; no fast-root stop changed a pick). It fires more often because M0's searches settle earlier.
- **Status: M0 is the A20 default** for the rollout3 X2-B leaf, offline and in the live advisor (ADR-0057;
  `STS_OOC_MCTS_LEAF_CALIBRATION=0` restores raw X2-B). Philipp chose it on 2026-10-23 without the fresh-seed
  confirmation, which would have come out IMPROVED only about one time in three at a true +1.4 pp. Later value
  candidates are tested against M0
  ([stage 0](../../experiments/evidence/value_death_price_20261023/README.md),
  [A/B result](../../experiments/evidence/value_level_ab_20261023/RESULT.md),
  [stop check](../../experiments/evidence/value_m0_stop_check_20261023/README.md)).

**Leaf-compare replay** (stages 1–2, 256 games of arm A, seven side searches per searched root, §663):
- **NOT QUALIFIED.** No rollout referee matches real play. Full-game rollouts (R_full) kill the Heart from act-1 roots
  at 0.08 against a real 0.23. Stopping them at the act's end and taking M0's value there (R_act) misses by 0.05–0.07
  in acts 1–2 and by 0.21 in acts 3–4.
- Exploratory: both referees predict M0's gain close to the A/B's M − A (+0.9 and +1.4 pp against +1.4).
- A leaf changes the played pick at 4–6% of searched roots, about as often as re-seeding the search (4.7%).
- No leaf changes an act-4 pick, because no act-4 rollout reaches a leaf. Act-4 OOC decisions depend only on the
  rollouts, and their level there is 0.49 against a real 0.70.
- Stage-4 candidates are therefore gated on the guardrails and on paired A/Bs, not on this metric
  ([result](../../experiments/evidence/value_leaf_compare_20261023/RESULT.md)).

## Heart leaf (opt-in) — §515 VALIDATION and CONFIRM gates FAIL

`STS_OOC_MCTS_LEAF_HEART_MODEL=<manifest>` (default off, issue #605; removed 2026-11-30) values rollout3 leaf ends
with a residual on the public X2-B margin, trained by fitted TD on rollout3 tails from §503 MAP
root snapshots and anchored on real Heart outcomes; it sees Act 4 boss distance, keys and key
reachability, Ritual Dagger damage and Searing Blow level. Key value comes only from the Heart
labels (no hand-set bonus, Philipp 2026-10-17). `models/candidates/heart_leaf_td1` beats Platt
X2-B on §503 VALIDATION BCE (0.3065 vs 0.3133) and AUC (0.724 vs 0.699) but over-predicts Act 3
(0.240 vs 0.202) and fails the pre-registered gate. heart1's value head ranks states within an
act better than both but has almost no level change between acts. The retrained
`heart_leaf_td2` adds a tree distillation of that critic as an input and an Act-4 offset. On the
§503 CONFIRM set (640 runs) it beats Platt X2-B on BCE (0.3345 vs 0.3479) and AUC (0.750 vs
0.726) and calibrates acts 2-4, but under-predicts Act 1 (0.093 vs 0.130) and fails the gate;
CONFIRM is spent. Philipp asked for a paired A20 A/B of td2 against the X2-B leaf anyway; §522 (512 pairs) is NOT_SHOWN
(reached Act 4 124 vs 137, Heart kills 42 vs 46) with more Act-1 deaths (114 vs 69).
td1/td2 also read the hidden encounter queue (`nextEliteId`, `nextFight0..2`), real in the §503
roots but sampled in play; `heart_leaf_td3` (feature schema v4) zeroes those columns and matches
td2 on VALIDATION (BCE 0.3034, AUC 0.731).
See the [result](../../experiments/evidence/heart_leaf_td_20261017/RESULT.md).

## Act-4 CTM survival model (A20 default, ADR-0048) — §527 offline FAIL, §534 A20 A/B NOT_SHOWN

`models/candidates/ctm_act4_survival_trees.txt` replaces the CTM survival probability of
Shield and Spear and the Heart. Offline it fixes the Heart (TEST death 0.70 predicted vs 0.68 observed, CTM 0.17) but
not Shield and Spear (§527). In the A20 student_sel stack at 512 simulations (512 paired seeds) it won 75 Hearts
against 82 for the control, NOT_SHOWN (McNemar p = 0.09, 3 vs 10 discordant). Both arms played identically through
Act 2. Philipp made it the A20 default afterwards (ADR-0048; `STS_CTM_ACT4_SURVIVAL_MODEL=0` restores).

## A20 CTM against today's real fights (§670, offline, 2026-10-23) — pessimistic at bosses; a per-fight calibration, A20 default since ADR-0058, does not lose at 512 seeds (§676)

Over the 97,561 real fights of the stage-3 A/B (§661), the deployed A20 CTM stack (Lizard correction, §470 boss shift,
Act-4 model) predicts too many deaths at most bosses and too much HP loss in Acts 2–4. On the odd seeds:
- The Heart: 0.486 predicted deaths against 0.370 observed. Act-1 bosses 0.093 against 0.050; Shield and Spear 0.080
  against 0.051.
- Act-3 bosses: 0.189 against 0.148, and the mean HP after a won fight 19 HP too low.
- It under-predicts deaths at the Awakened One, Reptomancer, Gremlin Leader, Slavers and event fights.

The table `models/candidates/ctm_calibration_pathb_a20_v1.json` (`STS_CTM_CALIBRATION`) adds a per-fight death-logit shift and HP-loss scale (34 groups: the encounter for elites and bosses, else
act and room). Out of sample it predicts better in both seed folds (odd seeds: death log loss 0.0731 → 0.0685,
won-fight HP error 8.5 → 7.7; even seeds 0.0717 → 0.0684, 8.5 → 7.7). On the 256 held-out stage 1–2 games it goes
0.0733 → 0.0698 and 8.2 → 7.6; the Heart 0.458 → 0.358 against 0.337 observed. Below 20 HP it makes Act-3 fights look
safer than they are (0.43 predicted against 0.47 observed; the CTM 0.49), and an HP term in the shift did not help.
A 10-seed smoke leaned against it (the control got further on all four seeds whose games ended differently), which
is no evidence at that size. Philipp judged the CTM by its precision, not by winrate, and made the table the A20
default (ADR-0058, 2026-10-23; `STS_CTM_CALIBRATION=0` restores the raw CTM, which older comparisons need).

The pre-registered 512-seed paired A20 guard against `=0` (§676, 2026-10-24; only WORSE would have turned the default
off) found no loss: Heart kills 26.2% against 24.0%, +2.15 pp [−1.17, +5.66], NOT_SHOWN, so the default stays. With
the calibration the search reached Act 4 more often (+3.71 pp [+0.20, +7.23], descriptive) and fought more Act-3
elites, at the same HP entering fights; kills per Act-4 arrival were the same (59.0% against 59.1%). A playing-strength
gain is still not shown. On the guard's own 24,186 real fights (new seeds, today's engine with fixes #831, #833, #835
and #836) the table again predicted better: death log loss 0.0711 → 0.0660, won-fight HP error 8.65 → 7.75, the
Heart 0.512 → 0.403 against 0.378 observed. Act-1 bosses improved there too; Act-2 elites, Slime Boss, Gremlin Nob
and Slavers got slightly worse
([evidence](../../experiments/evidence/ctm_calibration_20261023/README.md),
[PREREG](../../experiments/evidence/ctm_calibration_20261023/PREREG.md),
[smoke](../../experiments/evidence/ctm_calibration_20261023/SMOKE.md),
[guard result](../../experiments/evidence/ctm_calibration_20261023/RESULT.md)).

## A20 CTM HP-head fine-tune (§672, offline; A20 default since ADR-0059, §679) — the same deaths, closer HP after won fights

§672 fine-tuned only the HP head of the A20 fast CTM on the stage-3 A/B's 97,561 real fights and refitted the
calibration table on its scores (`models/candidates/ctm_finetune_hp_pathb_a20_v1.native` and
`ctm_calibration_pathb_a20_ft_hp_v1.json`). Its deaths are the old net's byte for byte, and both tables shift deaths
alike, so only the predicted HP after a won fight changes. Survival fine-tunes did not beat the §670 table.
Against ADR-0058's arrangement (old net + its table):
- on the 256 held-out stage 1–2 games, won-fight HP error 7.60 → 7.45 (−0.16 [−0.23, −0.09]);
- on the guard's 24,186 fresh fights (§676, played after both were frozen), 7.75 → 7.59 (−0.16 [−0.20, −0.12]), with
  the same death log loss (0.0660). The gain sits at bosses (Act-3 bosses 16.50 → 15.40, the Awakened One 19.19 →
  17.24, Act-2 bosses 17.07 → 16.57) and Shield and Spear (18.21 → 17.29). The Heart got slightly worse (18.45 →
  18.58), which the search cannot use: a won Heart ends the run.

Philipp judged the CTM by precision and made the fine-tune with its own table the A20 default (ADR-0059, 2026-10-24;
`STS_CTM_A20_HP_FINETUNE=0` restores the §470 artifact with the ADR-0058 table, which older comparisons need).
Playing strength is not measured
([fine-tune](../../experiments/evidence/ctm_finetune_20261023/README.md),
[default](../../experiments/evidence/ctm_finetune_default_20261024/README.md)).

## §494 student as a native OOC MCTS leaf (opt-in) — loses to rollout3 at A20 (§504)

`STS_OOC_MCTS_LEAF_STUDENT=<weights.bin>` (default off; removed 2026-11-30) scores non-terminal OOC
MCTS leaves with the §494 rollout-target student instead of rollout3
(`apps/one_combat/rollout_student.{h,cpp}`; weights exported from the §494
`selected.pt` by `tools/rollout_student_export.py`, not vendored). Native scores
match a float64 reference within 2.2e-7 on all 21,291 §494 TRAIN+VALIDATION leaves;
a one-seed A20 act-1 smoke used about 3.4x less MCTS CPU per decision with no
fallbacks. The pre-registered A20 paired A/B (§504, 128 seeds, Arm C environment) found
it **WORSE** than rollout3 at equal simulations (reached Act 4 31 vs 45, −10.9 pp
[−20.3, −1.6]) and **NOT_SHOWN** at 1536 simulations (32 vs 45), with act-1 deaths about
doubling; see the [result](../../experiments/evidence/rollout_student_leaf_20261017/RESULT.md).
It stays research-only: the §494 student does not replace rollout3 in this setup.

## Arm C inside A20 Heart rollouts (§493)

The completed 32-pair pilot is **NOT_SHOWN**: Arm C rollouts killed the Heart on
2/32 sources versus 1/32 for the existing chain, +3.125 pp with paired bootstrap
95% CI [0, +9.375] pp and exact McNemar p=1.0. Only one pair differs on the primary
outcome; improvement and noninferiority are unqualified. Mean floor 33.281 vs
30.875 is descriptive, not an alternative promotion endpoint.

Both arms used Arm C tree priors, exact-10k Silver real combat, three CTM leaf
combats and native X2-B. Their shared 0.25 thread-CPU-second OOC decision allowance
passed resource gates: every nontrivial completed search stopped on budget, no
ceiling hits or aborts; median simulations 28 with C vs 161 with the chain.
Actual median CPU was 254.74 vs 251.50ms. Total CPU/run was 40.550 vs 37.002s,
including different trajectory/decision counts, not equal-total-CPU matching.
All 511,121 C rollout steps and both arms' model-prior builds scored with no
fallback. No training, extension, default change or promotion follows.

The explicit `LEAF_POLICY=heart1` feature remains optional; legacy `prior` still
uses V4. A stopped initial canary exposed a no-search boundary classification
bug in the validator; the preserved failed attempt was excluded, and a narrow
reviewed repair preceded fresh accepted canaries and the untouched cohort.
[Evidence](../../experiments/evidence/arm_c_rollout_20261016/README.md),
[protocol/amendment](../../experiments/evidence/arm_c_rollout_20261016/PROTOCOL.md).
The evidence applies to greedy C rollouts at this allowance; sampling and larger
allowances remain open questions.

## A20 Heart rollout distillation (§§491–492)

The selected public heart1-record student is **NOT_SHOWN** after the user-authorized
software-fault recovery in §492. The same already-opened 16-source holdout yielded
7,716/7,716 valid rows and 259 groups. The frozen count MLP blended 50/50 with X2-B
cuts rollout-target MSE by 54.67% (0.019559 vs 0.043148), but concordance gains just
0.002225 (required 0.02), regret is 0.025438 vs X2-B 0.023040, and regret-improvement
95% CI [-0.007125, +0.002174] spans zero. Complete measured Python speedup is 1.493×
(required 4×); feature construction dominates tensor inference. All candidate
conditions fail. Lower prediction error does not establish better choices.

The original §491 evaluation crashed after its opening latch because per-source
metrics shadowed the token tensor. Its `INVALID_TEST_EXECUTION` bundle remains
unchanged. The user explicitly authorized one isolated retry with that bug fixed;
independent review approved unchanged weights, vocabulary, data, selection and
gates. §492 reran only the normal corrected evaluation, with separate producer
and recovery-analysis provenance; no collection, fitting or tuning was repeated.
This is recovery of the same opened holdout, not fresh independent replication.
[Recovery evidence](../../experiments/evidence/heart_rollout_distill_recovery_20261016/README.md)
and [amendment](../../experiments/evidence/heart_rollout_distill_recovery_20261016/PROTOCOL.md).

The A20 Heart/key-collection producer uses distilled heart1 Arm C as **tree prior
only**, with V4 rollout chain fixed. The original 64 sources and six fits completed
locally. Earlier interrupted V4-prior data remains excluded; Opus §490 is a frozen
historical reference with unavailable raw cloud corpus. Labels are rollout3
surrogates ending in X2-B, not true Heart-win probabilities. Public/native parity,
Heart-win prediction, native speed and gameplay improvement remain unqualified.
No port, gameplay A/B, default promotion or student-driven policy iteration follows
from this failed candidate gate.

## Fair native OOC decision quality (§395)

The controlled non-MCTS research reference uses public-eight-future native
fallback scoring and the optional-Ruby-Recall eligibility correction with keys
off. Both remain opt-in. At base `a4b3df35`, `STS_FAIR=1` alone does not remove
actual unrevealed encounter identities from native floor/win fallback inputs;
historical reference scores cannot qualify this changed profile. The wrapper
passes hidden-state invariance and source/RNG preservation checks, within its
documented conditional-sampler scope.

Fresh development rejected broad REST-gate removal, the shop feature correction
as a strength candidate, and their combination. Narrow full-health REST
exclusion and shop-gate removal each gained one win in 128 pairs. Reversing
fallback `REMOVE` acquisition-weight ordering gained two wins in its separate
128-pair cohort and was selected by the frozen exploratory rule. Its one
fixed 512-pair confirmation is **CONFIRMED_IMPROVEMENT**: 395/512 versus
381/512, 27 candidate-only and 13 control-only wins, +2.734375 pp with paired
95% interval [+0.390625, +5.2734375]. The lower bound and predeclared 2 pp floor
both pass. This applies to immutable `d35b42b1` and its corrected-fair profile;
development was not pooled, and no live-game or merged-source qualification
follows automatically. All pairs and runtime gates passed; search safety-limit
endpoints remain documented diagnostics.
Card win-head ranking with preserved floor take/skip lost its discovery screen.
The original campaign changed no production defaults. After reviewing the
confirmation, the user authorized ascending fallback REMOVE ordering as the
default in a separate implementation change. `STS_OOC_REMOVE_LOW_OBTAIN_WEIGHT=0`
retains the legacy ordering for rollback and reproduction. This promotion
does not extend the frozen result to other profiles or qualify live-game parity.

The completed 32-source GEN2 experiment did not establish conditional selection
gain: rollout-selected −1.171875 pp, source-cluster 95% [−5.46875, +3.125]. The
large gap between selection and independent evaluation supports concern about
small-K selection optimism. Queue-blind historical P0/F2 model results do not
identify a useful replacement. Their retained latent counters and older
privileged-teacher labels remain scope limits; this conditional diagnostic does
not qualify the current fair runtime. Calibration bias does not by itself
explain ranking quality.
Exact profiles, alternatives, decision audits and limitations are in the
[original research packet](../../experiments/evidence/ironclad_a0_overnight_20261008/README.md).

### Boss-relic selection precision (§398) — execution blocked

The separately authorized K4-versus-K16 follow-on attempted all 32 fresh
sources (`610084200..610084231`) using the unchanged `3ed91ab3` producer,
at most one boss-relic state per source and common futures. Selection was
allocated k0–3 versus k0–15, followed by shared independent evaluation k16–31.
Thirty-one sources completed; source `610084217` exceeded its fixed
1,800-second cap. The all-source contract is `INVALID` and the primary is
**`EXECUTION_BLOCKED`**. Neither choices nor efficacy evaluation were produced;
there is no quality verdict and no completed-31 substitute analysis.

Collection used six one-thread workers for 100.414696 minutes elapsed.
Observed emitted CPU was 9.184214 core-hours, censored by unavailable timeout
source and unfinished continuation costs. The timeout's saved branches averaged
17.4739 CPU seconds, 2.43 times the planning average. Recorded profiles support
a compute-cost tail without a recorded fatal fault; interrupted work remains
uncertified. All allocated attempts and partial files were preserved, with no
retry, replacement, cap change or remaining game worker.

Selection precision remains unresolved. The earlier RemoveLow confirmation
is unchanged, and no new training, deployment or automatic continuation is
qualified. Future efficacy use requires a new authorized protocol that
discloses this failed allocation and addresses per-source runtime tails.
See [ledger §398](../../experiments/ledger-06.md) and the
[follow-on evidence and reviews](../../experiments/evidence/ironclad_a0_k_precision_20261008/README.md).

## Live OOC MCTS on vs off (§384) — MCTS loses

**Measured (2026-10-06, §384).** This is a paired 128-seed pilot
(`48000000..48000127`, §377 live profile, act-3 stop). Live OOC MCTS ran at
2048 sims with the default `screengbm` leaf, against the same flat exact-10k
Silver pipeline with MCTS off.

MCTS lost **−21.9 pp wins, 95% [−32.0, −11.7]** (56.3% vs 78.1%). Floor was
−1.46 [−3.16, +0.27], at 2.0x the time. Against learned stopping without MCTS,
the gap was −17.2 pp [−28.9, −4.7] at 4.7x the time. Flat exact-10k versus
learned stopping was +4.7 pp [−4.7, +14.1], so the exact-10k precondition
costs time, not detectable strength.

MCTS losses concentrate on boss floors, and MCTS wins end with less HP. The
CTM's training on vendored Silver from before ADR-0021 is one candidate cause
(**Open question**, #418). OOC MCTS stays off, and #399 and #415 have no
qualified teacher.
[Evidence](../../experiments/evidence/ooc_mcts_vs_off_pilot_20261006/README.md).

**#418 retrained CTM (2026-10-09, §412).** The CTM retrained on the Path B
learned-stop corpus (pathb-r2, escape capability only) passed the offline A/B
(mostly a better fit to the current teacher's boss HP). In live OOC MCTS on
128 new pairs it was `NO_DIFFERENCE_DETECTED` against the production CTM,
+5.5 pp [−2.3, +13.3], non-inferior at 10 pp. Neither MCTS arm beat MCTS off
(cand −1.6 pp [−10.9, +7.8], production −7.0 pp [−16.4, +2.3]), so the
refreshed CTM does not establish a reason to turn OOC MCTS on (**Inference**).
Philipp chose to swap the production CTM pins to pathb-r2; OOC MCTS stays off.
[Evidence](../../experiments/evidence/ctm_live_ab_418_20261009/README.md).

The A0 Writhing Mass/Ritual Dagger intersection remains unqualified in both
selected pathb-r2 artifacts. The standard artifact's downstream tensors match
`95e07d97c34a2b220a2ed5d570b2680b190f647c5a5cca945c52a2109e8cd0f0`,
the checkpoint bound by the failed exposure report in §412. The fast artifact's
downstream tensors instead match the later S19 checkpoint
`06709aed52532085e99a47c5c7f07174a915038227232954cc16d60fa35809d4`.
Its conditional validation gate does not establish intersection exposure
qualification; the standard checkpoint's failure is not a measured failure
of that different fast checkpoint. The earlier sparse Ritual head was only
a warm start for these refits. Extending that warm start's fit cannot be
interpreted as repairing either deployed head. Capability guards stay in
place pending stack-specific composition and native qualification.
[Artifact custody](../../experiments/evidence/ctm_ritual_validation_20261017/custody.json).
A frozen 32-draw VALIDATION diagnostic (§511) scores 143 rows from 68 sources
with near-zero exposure gap, but every observed Dagger increment is zero.
A TRAIN/VALIDATION census has only three positive increments in 1,238 rows.
This does not qualify growth, standard-Brew coverage or active-Tail
composition. Deterministic fixtures subsequently reproduced lost final-kill
Ritual growth and false half-dead growth in the producer. The fixed transfer,
eligibility and shared native kill budget match vanilla semantics. Old rows
lack the action history needed to repair them, and later pre-state decks also
reflect the old growth. Corrected-source data is required before renewing
affected Ritual growth qualification; the existing artifacts are preserved.
[Diagnostic evidence](../../experiments/evidence/ctm_ritual_validation_20261017/REPORT.md).
The reviewed corrected-source canary (§512) completes one reused TRAIN source
in 16.344 s with 24 valid RAW rows and zero quarantine. It observes two +3
increments, including Writhing 18→21. This establishes positive producer
behavior only. Key collection was ON by the current compiled default, so it
is not historical-teacher reproduction; future collection must freeze that
objective explicitly. Controlled upgraded/multicopy and Brew/Smoke coverage
and a reviewed Ritual-only fit/export adapter remain prerequisites. Neither
the old all-zero cohort nor this one source qualifies changed weights.
[Corrected canary evidence](../../experiments/evidence/ritual_corrected_canary_20261017/REPORT.md).
Follow-up (2026-10-17):
- Controlled coverage pilots §505/§506 reached coverage in every non-Smoke cell. With a Smoke Bomb held, Silver
  escapes in about 87% of fights.
- The Ritual-only refit (§507) cut Writhing NLL from 0.514 to 0.350. The non-Writhing margin was waived by owner
  override.
- A 64-seed A/B (§508) was identical on every pair, because no run held a Dagger.
- The refit pair is now the A0 default (ADR-0044).
[Refit evidence](../../experiments/evidence/ctm_ritual_refit_20261017/REPORT.md).

**Root selection × cpuct (2026-10-09, §414).** On 128 new paired seeds with the
pathb-r2 stack, picking the OOC MCTS root option by mean Q instead of visits
loses 30–44 pp at every cpuct (cpuct 1.5: 41.4% vs 78.9%). With visits, cpuct
0.5 and 1.0 tie 1.5, and 3.0 is worse (−10.9 pp). The Q arms skip about a third
of card rewards, so the screen leaf's own preferences are worse than the V4
prior's (**Inference**). Root selection stays `visits`, cpuct 1.5.
[Evidence](../../experiments/evidence/ooc_mcts_q_select_screen_20261009/PREREG.md).

## Screen-aware OOC leaf value (#379) — offline preparation

At current-main baseline `a59d7e47`, the frozen 1,024-source DECISION corpus
passes its narrow custody audit; DECISION TEST remains numerically unopened.
Exact current S0 uses the actual adapter continuation with explicit X2-B.
Both historical producer versions pass seven-file byte-identical reconstruction
canaries. A 1,024-state VALIDATION S0 pilot passes; reconstruction dominates cost.

The provisional direct-value mask is `boss_relic`, `rest`, `shop`, `treasure`.
Events, selectors and rewards retain fallback because the frozen public screen
schema omits some visible offers or known suspended parent effects. This is a
representation decision, not a predictive-quality verdict. S1/S2 tooling uses
one fixed small typed encoder and changes only per-screen versus shared heads.
All three fixed initializations for each arm have completed, without selection.
The first full VALIDATION recovery stopped after 14 exact replays: 13 S0 passes
and one strict Golden Idol public-state mismatch. Historical producers infer
that event's trap phase from relic possession; current main uses `info.phase`.
The original snapshots are preserved. A version-bound offline import adaptation
must pass review and regression before a new protocol reuses qualified replays.
No model is qualified or integrated, and no default or gameplay claim changes.
See [ledger §382](../../experiments/ledger-06.md) and the
[evidence packet](../../experiments/evidence/screen_leaf_379_preflight_20261005/README.md).

## OOC MCTS tree reuse / rerooting (#339) — closed after measurement

**Closed (2026-09-26, §361).** On the representative 2-seed OOC 2048 workload:
- Full-state (RNG-counter) identity never matches the previous search's tree.
- Public-state identity matches 58% of searched decisions, but only within
  noncombat stretches.
- Rerooting to the single matched particle keeps a median of 30 visits, 0.90%
  of searched simulations. Direct selected-branch rerooting is not implemented.

Merging publicly identical particles (upper bound 26.6%) would be a separate,
semantics-changing proposal; it is an open question.
[Evidence](../../experiments/evidence/ooc_reroot_opportunity_2026-09-26/README.md).

## OOC MCTS prior guidance at A20 (§532, §557) — max-Q root pick WORSE, temperature 3 not shown in full runs

With the student_sel prior the search spends a median 97.8% of root visits on the prior's top move, and the executed
move is the prior argmax in ~90% of roots. In an Act-1 A20 screen (64 paired seeds), `STS_OOC_MCTS_ROOT_SELECTION=q`
lost 20 HP and 25 more Act-1 runs, and q with prior temperature 3 still lost 9 HP, so the leaf's Q ranks options worse
than the prior. `STS_OOC_MCTS_TEMPERATURE=3` (visit pick) was +3.1 HP [−2.1, +8.3] with ~13% more OOC CPU: a screen
pass. The full-run A20 confirmation (§557, 256 paired seeds) gave 37 vs 42 wins, −2.0 pp [−6.6, +2.7]:
NOT_SHOWN. Defaults unchanged (temperature 1, visit pick).

## OOC MCTS equivalent-outcome merging (#384) — opt-in, inconclusive

**Measured (2026-09-28, §367).** Pooling search-equivalent sampled particles
(`STS_OOC_MCTS_MERGE_OUTCOMES=1`) removes the 49-55% duplicate decision nodes
and deepens trees from 4 to 11-15 levels at the same budget. A paired
128-seed cohort (`38410000..38410127`) found no detectable play-strength
change: `floor + 10*won` -0.25, 95% [-2.46, +1.96]; wins 86 vs 83; about 13%
slower. Default stays off. Open question: whether it matters once #379
replaces the playout leaf.
[Evidence](../../experiments/evidence/ooc_merge_outcomes_2026-09-28/README.md).

## OOC MCTS contextual deck-prior offline qualification

The newly trained 3,200-parameter contextual deck block is
**`CONTEXTUAL_SEMANTIC_PRIOR_PASS`** against PR #329's saved authoritative
prior trace. On 6,317 unique prior-covered non-singleton inputs, top semantic
action agreement was 98.89%, median TV 0.000109, and p90 TV 0.018815. The
historical source-policy gate also passed at 97.95% agreement, median TV
0.003128, and p90 TV 0.034804. All broad-screen guards passed; SHOP agreement
was 97.70% with median/p90 TV 0.002183/0.016985. The missing old student
checkpoint was not recreated; this is a new seed-0, 30-epoch representation
student frozen outside the worktree. This qualifies offline fidelity only. No
native contextual inference, MCTS/gameplay smoke, policy-strength test, or
default change was made. A separate native implementation and parity/runtime
task is the next step. See [ledger §356](../../experiments/ledger-06.md) and
the [evidence packet](../../experiments/evidence/ooc_contextual_semantic_prior_2026-09-25/README.md).

## OOC 20% gap-stop quality gate

The merged opt-in rule `512 -> stop when the top-two root visit gap is at
least 20%, otherwise continue toward 2,048` has **mechanism/speed PASS** and
the final independent quality confirmation is **`OOC_GAP_STOP_20_FINAL_PASS`**.
At frozen source `495fa147517fdc42e631c513bde5a87b3bb25144` and the exact
control/treatment configuration, the 16-pair OMP1 smoke reduced total OOC
simulations by 41.4%, median MCTS CPU by 36.6%, and median full-run CPU by
13.0%. Its 9/16 treatment versus 10/16 control result is smoke-only (three
control-only versus two treatment-only wins) and is not a gameplay-quality
conclusion. The full `12003000..12003063` quality gate did not complete:
control seed `12003058` became a long-tail runtime pathology under OMP12;
isolated OMP1 reproduction also exceeded the bounded runtime without a
completed row, while four other OMP12-to-OMP1 control parity checks matched
all non-time MCTS counters and outcomes. The pathology boundary is unknown.
No evidence from this incomplete cohort supports rejecting the 20% rule; its
quality result is unresolved and it authorizes no default promotion.

The original `12003000..12003063` cohort remains closed as
**`OOC_GAP_STOP_20_QUALITY_INCONCLUSIVE_RUNTIME`**: control seed `12003058`
became pathological and was not replaced. Its partial rows are diagnostic
only. The independent `12004000..12004063` confirmation then completed all
128 runs under the same frozen artifact, using one OMP1 process per seed, up
to 12 external workers, and a 600-second per-process ceiling. Control and
treatment each won 44/64; the paired win-rate delta was **0.0 pp**, with
bootstrap 95% CI **[-12.5, +12.5] pp**. Discordant pairs were 16/64 (8
control-only, 8 treatment-only). Mean floor changed by **-0.75** (CI
[-2.61, +1.05]) and mean ending HP by **-6.56** (CI [-15.39, +2.13]); these
point estimates warrant attention in the final confirmation but are not a
convincing quality regression. The rule is therefore **PROMISING**, not
“equivalent”; no default promotion has yet been made.

The final independent paired cohort `12005000..12005127` completed all 256
processes with valid provenance and clean exits. Control won 95/128 and
treatment 88/128; the paired win-rate delta was **-5.47 pp**, with deterministic
paired-bootstrap 95% CI **[-12.50, +1.56] pp** and exact discordant-pair
binomial p **0.189**. Mean floor changed **+0.06** (CI [-1.26, +1.33]) and
mean ending HP changed **-1.47** (CI [-7.01, +3.97]). Treatment produced
11,777 gap stops across all 128 seeds; control produced zero. The result is
**`OOC_GAP_STOP_20_FINAL_PASS`**: no meaningful quality regression was detected
at this bounded confirmation, combined with the previously established speed
benefit. This is not equivalence proof and does not promote the flag to the
default; independent review remains required. See [ledger §315](../../experiments/ledger-06.md)
and [the final evidence packet](../../experiments/evidence/ooc_gap_stop_20_final_20260918/README.md).
The packet also records an unresolved self-test-only RNG assertion seen when
the full Silver environment was supplied to `oocmctsselftest`; the 256 actual
gameplay processes passed runtime/provenance validation, but the assertion is
not considered cleared.

Semantic confirmation section verified 2026-09-10 at producer `a6c2abb`;
other sections retain their prior verification and linked evidence.

## rollout3 OOC MCTS (§422) — replicated, about 16x CPU, not a default

OOC MCTS with the V4 prior, 2048 simulations and a native `v_win` leaf after 3 additional CTM
combats (`STS_OOC_MCTS_LEAF_COMBATS=3`, `LEAF_VALUE=native`) won 115/128 vs 101/128 for MCTS off
on the current pathb-r2 CTM (control: MCTS off on the §411 research base with flat exact-10k Silver,
not the production defaults, so 78.9% is not the default stack's win rate): +10.9 pp [+2.3, +19.5], boss deaths 11 vs 23. It cost about 936 s
per run on one CPU (off: 57 s) at §422; exact batching of the native shop/card/removal valuation inside the
rollouts (§437, bitwise identical play) cuts that by a seed-dependent 1.13–1.7x per run (1.38x over four seeds), and about 20% of OOC decisions fall back to V4 on Lizard Tail
support aborts. This reproduces §277 (old V2 CTM) and contrasts with the `screengbm` leaf (§384,
−22 pp) and the 0/1 boss-rollout leaf (§391, 9/32, saturated value). Pricing the Lizard states with a
Lizard-capable research CTM (§423, `lizardFairy` + `lizardBrew`) removes the aborts (fallback 2.4%) but
does not win more: 86.7% vs 89.8%, −3.1 pp [−10.9, +4.7], NOT_SHOWN. Since §435 that Lizard-capable artifact is the default OOC MCTS CTM, so
rollout3 on the automatic stack no longer aborts on active Lizard Tail states (A0 census: 47 aborts → 0 on 8 seeds). §422 and §424–§430
ran the automatic stack when it was the #418 model; to reproduce them on a commit after §435, add
`STS_OOC_MCTS_COMBAT_MODEL=selfplay/models/combat_transition_deepsets_pathb_r2.native`,
`STS_OOC_MCTS_BREW_FALLBACK_MODEL=selfplay/models/combat_transition_near_full_escape_pathb_r2.native` and
`STS_OOC_MCTS_ACTIVE_LIZARD=1` (or run their recorded commits). Likewise a rollout3 promotion based on §433 rests
on the #418 model; enabling rollout3 after §435 also brings in the Lizard model, whose win-rate effect §423 did
not show either way, so a promotion note must name the CTM it was measured with. At 512 simulations (§424, 331 s per run)
rollout3 lands between off and 2048: 84.4% wins, +5.5 pp [−3.9, +14.8] over off and −5.5 pp [−12.5, +1.6] vs 2048,
both NOT_SHOWN. One-setting variants on the same seeds (§427–§430): fewer sampled outcomes per chance node
(`WIDEN_K=1`, `WIDEN_ALPHA=0.25`) is WORSE, −10.9 pp [−19.5, −2.3] (p = 0.02 uncorrected, 0.08 Bonferroni over four arms), back to the off win rate; 4096 simulations
(+3.1 pp, about 1.9x CPU), more outcomes (`WIDEN_K=4`, `WIDEN_ALPHA=0.75`, +1.6 pp, about the same CPU) and 5 rollout
combats (−2.3 pp, 37% V4 fallback, mostly Lizard Tail support aborts) are NOT_SHOWN against 2048. With the Lizard-capable CTM (§446, rollout5
vs rollout3 both rerun on one commit after #496) rollout5's fallback drops to 2.9% but it is still NOT_SHOWN: 113/127 vs
111/127, +1.6 pp [−4.7, +8.7], at about 1.5x the CPU. Runs from §422–§430 do not rerun byte for byte on commits after
#480 (Face of Cleric fix `c7641b07`), so later comparisons rerun their controls. On 256 fresh seeds
(§433) 4096 simulations with the broad widening won 87.5% vs 77.7% for off, +9.8 pp [+3.9, +16.0], CONFIRMED; plain
rollout3 won 83.2% (+5.5 pp [−1.2, +12.1] over off, combo − rollout3 +4.3 pp [−1.6, +10.2]) at about half the CPU
(893 vs 1,536 s per run). `STS_OOC_PUBLIC_FUTURES` was off, which favours `off` (#397). Open: choosing between the two
for a default proposal, prior-only and merging variants. With the V4 prior and the V4 leaf policy both replaced by uniform choices
(§441, 128 of the §433 seeds), `combo` loses wins: 85.2% vs 93.0%, −7.8 pp [−15.6, −0.8], WORSE (McNemar p = 0.064);
that search ties plain rollout3 at lower CPU (about 0.5–0.8x on equal binaries, **Inference**). Prior and leaf policy
changed together, so which one carries the loss is open.
Swapping the leaf and fallback win model `STS_WIN_NET` from B0 `v_win` to the public X2-B (§444) in `combo` (§449,
128 fresh paired seeds, `STS_OOC_PUBLIC_FUTURES=8` in both arms) is NOT_SHOWN: 114/128 vs 111/128, +2.3 pp
[−5.5, +10.2], McNemar p = 0.70, at the same CPU. The data do not argue against X2-B, but do not show a gain either.
Philipp made it the OOC MCTS default win model (ADR-0029); `STS_WIN_NET=1` reproduces earlier B0-based OOC MCTS results.
On 128 fresh paired seeds (§451, B0 leaf) neither 8192 simulations (117 vs 118 wins, −0.8 pp [−7.0, +5.5], 2x
MCTS CPU) nor `WIDEN_K=8`, which samples a fresh chance outcome on every visit (119 vs 118, +0.8 pp [−5.5, +7.0], same
CPU), is shown better than `combo`; `combo` won 92.2% there.
At A20 (§457, 128 paired seeds, floors reached) `combo` with today's default CTM, which sees almost no A20 death risk,
is WORSE than off by 6.2 floors [−9.4, −2.9]; with the §443 A20 candidate CTM it is not shown different from off (−0.5
[−2.7, +1.6]), but missing Lizard Tail support sends 65% of its decisions to V4.
With Lizard Tail support added to that A20 CTM (§458, same seeds, V4 fallback 2.2%) `combo` reaches 6.0 floors
further than off [+2.7, +9.4], mostly by surviving act 1; wins 12 vs 9 of 128 are not separated.
Where the CPU goes (§436, one seed, `gprofng`): `CompactTreeNet::predict` about 32%, the CTM encoder about 28%,
the V4 network about 25%, the Silver simulator only about 5%. A bit-identical vectorized CTM `linear` cuts a
rollout3 run by about 10%. On top of §436/§437 the CTM was still about a quarter of rollout3 CPU, almost all in the
DeepSets per-token MLPs of unprepared leaf-rollout samples; an exact per-token memo plus reuse of the shared HP
encoder (§439, bitwise identical play) makes the CTM 2.8x cheaper and a rollout3 run 1.20–1.24x faster, leaving
the CTM at about 10%. With the V4 rollout policy the floor-model calls of the native shop plan, card pick and removal pick
were about 20% of rollout3 CPU after §437 (8% with a uniform rollout policy, which rarely reaches the planner); a
packed tree layout halves them, bit-identically, 1.13–1.19x per run (§442). The largest remaining rollout3 cost is
the V4 network in the rollout gates (about 21%); cached deck tokens and transposed dense layers cut it about
2.8x, bitwise identically, 1.29–1.41x per run (§450). On the A20 winrate-check stack (student_sel as rollout
policy) student forwards inside rollout3 leaves were about 70% of a run and real Silver combat 2–3%; exact kernels
halve the forward and cut OOC MCTS CPU 1.67–1.77x per unit with identical play (§533); an output memo and AVX-512 projections take another 1.15x of run CPU (§535).

## OOC MCTS on the A20 gold decisions (§425) — not shown better than the heuristic

Scored offline on the §419 gold labels (386 verified decisions; every option was meant to be played out 16 times,
but §432 found the futures shared encounters and battle RNG, so each label has far fewer than 16 effective samples),
OOC MCTS with A0-trained models picks options with mean floor regret 4.35 (`prod` settings) and 4.22
(`rollout3`) vs 4.55 for the heuristic and 4.88 for random; both differences have CIs spanning zero.
`rollout3` aborts about a quarter of its A20 searches (Lizard Tail, `hp_envelope`). **Open question:**
whether A20-trained leaf/prior models change this; the replay tooling (`STRATEGIC_MCTS_TARGETS`) reruns
the same decisions with any model environment.

## A20 rollout-leaf compression (#507) — four early MAP targets measured; compression untested

The selected research teacher is PR #524's §458 `combo_liz`: the A20
Lizard-capable CTM pinned by
[ctm_artifacts.txt](../../experiments/evidence/ooc_a20_lizard_458_20261013/ctm_artifacts.txt)
at data commit `c507cebb000cbb308e9ad833721c85ea357af0f1`, with the
[unchanged arm environment](../../experiments/evidence/ooc_a20_lizard_458_20261013/arm_env.sh).
That means 4096 OOC simulations, widening K=4/alpha=0.75, three additional CTM
combats, V4 prior/continuation and native public X2-B bootstrap. The candidate
remains **NOT_QUALIFIED**; selecting it for research does not waive its A20
boss/Lizard gates or promote a default.

Preserved §458 summaries and the §445 decision-root short-branch labels do not
contain the required internal leaf input/target pairs. CTM combat-transition
and gate corpora serve different purposes and are not leaf training data.
The first implementation milestone is the bounded
[leaf capture interface](../architecture/out-of-combat.md): exact returns from
existing evaluations, candidate inputs, provenance and final search status.
The [§461 one-seed A20 collector canary](../../experiments/evidence/ooc_leaf_capture_461_20261013/README.md)
passed: capture off/on had identical deterministic results, decisions, root
statistics and work counts. The bounded first 64 roots produced 286 structurally
valid leaf samples (207 Act 1, 79 Act 2), with no capture errors or root aborts.
Five continuations ended terminal; their inputs were still decision boundaries.
Observed CPU was 267.8 vs 270.9 seconds (+1.18% in one pair, descriptive only).
This reused historical seed is diagnostic, not a holdout or a quality comparison.

The [§462 one-leaf replay](../../experiments/evidence/ooc_leaf_replay_462_20261014/README.md)
also passed: decision 0, sampled ordinal 1025, an initially nonterminal MAP
leaf, returned exactly `0.6771143269743937` in the parent and isolated child.
Forking before evaluation preserved the original model/state ID, callbacks,
policy, caches and RNG; endpoint, combat/step counts and final RNG matched,
with source state/path unchanged. The diagnostic stopped before a real action
and used 0.907 CPU seconds. This proves only one inherited-memory replay;
the JSONL remains an incomplete observation, not a serialized replay snapshot.

The [§471 conditional target pilot](../../experiments/evidence/ooc_leaf_stability_471_20261014/README.md)
returned **STABILITY_MEASURED** for the first four distinct MAP candidate inputs
from the first two historical roots. These are correlated Neow-transform
variants at Act 1/floor 0, not a representative MAP cohort. Each had sixteen
fresh planner streams and one exact original-RNG control. All controls and
both full parent-root records matched; all 64 new-stream evaluations were
supported and nonterminal. Per-leaf sample SD was 0.0433–0.0873 and estimated
SE16 was 0.0108–0.0218. All met the prespecified descriptive SE16≤0.05 flag,
which is not a training gate or error guarantee. The four means span only
0.01997; reliable sibling ranking has not been shown.

This measures the teacher's iterative future-redraw kernel conditional on
complete inherited snapshots, including fixed hidden counters and pool
membership. It does not estimate an expectation conditioned only on the public
input. The next evidence needed is separately bounded coverage across distinct
source runs and later MAP states, with terminal/support coverage and explicit
public-input sufficiency (#506). No such expanded run is preregistered by §471.
A seed-disjoint student fit, ranking/calibration, latency and matched-CPU
gameplay remain untested. Seeds/RNG/endpoint values must never enter student
predictors. The teacher remains NOT_QUALIFIED and no scientific compression
verdict exists.

## V4 OOC token net at A20 (§419) — keep the A0-trained net

The deployed V4 was trained on A0 only (ascension input clamps to +8 at A20). Neither
feeding training-constant inputs as 0 (`STS_OOC_STRATEGIC_TOK_CONST_GUARD`, −1.2 floors,
CI spans 0) nor a Q-head retrain on A20 full-run one-ply labels helped: on 4.9k labeled
decisions NOT_SHOWN (−1.1 floors), on 10.0k decisions RETRAIN_WORSE (−5.6 floors
[−7.75, −3.38], wins 16 vs 29 of 256). Offline no retrain beats the heuristic action it
overrides (strict Q top-1 0.30 vs 0.34). **Inference:** these labels are too noisy for this
route; a better A20 OOC policy needs a different label source, not more of the same data.
§432 found one reason: the corpus's 4 branch futures shared their combats and differed only in out-of-combat choices.

At A0 (§448, map gate on, 128 paired seeds) the gate margin matters more than the training ascension: A20 V4 wins
55/64/83/94/98/90 and A0 V4 70/76/78/78/96/98 of 128 at margins 0/0.25/0.5/1/2/4, heuristic only 86; playing every
V4 argmax (margin 0) loses runs, including to Knowing Skull HP payments. On the Gold2 decisions V4's gains over the
heuristic come from events (mostly Neow), shop and rest-vs-smith, its losses from map and upgrade targets;
§425 OOC MCTS picks also gain on the map. **Open question:** whether the map gate costs wins at margin 1 (no
same-seed map-off arm).

## Independent branch futures and short-branch labels at A20 (§432)

`strategicgen2` branch futures only varied the agent RNG, so `STRATEGIC_BRANCH_FUTURES>1` shared encounters
and battle RNG and diverged only through out-of-combat choices; `STRATEGIC_BRANCH_RESEED=1` (default off) gives each future its own battle RNG and act
encounters. On a rerun of the 262 gold seeds with 16 independent futures, short-branch labels (3 fights,
8 independent futures, then the floor value trees) pick options with 1.25 floors regret vs 2.26 for the
heuristic (+1.01 [+0.56, +1.52]) and 1.98 for the deployed V4; A20-fit and A0 floor trees tie in this role.
**Open question:** whether a policy trained on such labels plays better live.

On 53.5k such labels from fresh A20 seeds (§445), the best learned picker, a GBM on the strategic row, reaches
1.73 floors regret on the same gold set: better than the heuristic (+0.53 [+0.25, +0.84]) but not shown better
than V4 (+0.25 [−0.20, +0.69]). V4 Q-head retrains on these labels match V4, and halving the data barely moves
the GBM on Gold2; more labels give small held-out gains that Gold2 cannot resolve (Inference). Played live on every OOC decision at
A20 (§447), the GBM wins 3 of 128 runs vs 16 for the current stack (floors −2.21 [−5.29, +0.80], NOT_SHOWN by
the pre-registered rule), so Gold2 regret did not predict whole-run play.

## CTM vs low-sim Silver as a combat model (§408) — forecast accuracy needs a corrected comparison

**2026-10-14 mechanism correction:** the §408 producer changed six
`GameContext` RNG streams but retained `gc.seed`. Both the frozen producer
revision and current `BattleContext::init` initialize four ordinary combat
streams from `gc.seed + floorNum`, overwriting those redraws. Silver forecasts
therefore shared part of the reference fight's hidden future, unlike the CTM's
marginal prediction. The historical numbers below remain as-run measurements;
their accuracy advantage does not establish independent-future forecasting
superiority. This finding does not reclassify §411 gameplay without checking
its separate OOC future resampling. The bounded [A20 teacher protocol](../../experiments/evidence/a20_teacher_comparison_20261014/PROTOCOL.md)
uses a corrected, A20-only initialization kernel and keeps the old modes
unchanged. The user selected completed gen6 E from PR #541; its v2 support is
integrated from `main` merge `531db3e3`. The [bounded A20 attempt](../../experiments/evidence/a20_teacher_comparison_20261014/gen6E-attempt-1/RESULTS.md)
(§480) passed actual-model parity and its excluded canary, but one of four
cohort sources hit the fixed 180-second CPU cap. The exact verdict is
**INVALID_OR_INSUFFICIENT**. The completed sources are not a replacement panel;
there is no teacher-quality or optimal-budget conclusion. All outputs are
preserved, with no retry, extension, training or default change.

The user authorized a separately frozen [v2 follow-up](../../experiments/evidence/a20_teacher_comparison_20261014/PROTOCOL-V2.md)
with flushed replay progress, 600 CPU/900 wall seconds per source, canary
`97150801` and four fresh sources `97150810–97150813`. It preserves the model,
controller settings, source/reference and analysis, and does not pool §480.
The [completed follow-up](../../experiments/evidence/a20_teacher_comparison_20261014/gen6E-attempt-2/RESULTS.md)
(§481) is **DESCRIPTIVE_COMPARISON_MEASURED**: 14 supported states (6/4/2/2
per source), all exact controls/progress/custody checks pass. Principal
equal-source HP RMSE: CTM 9.246, plain2k 6.605, prior2k 8.171, plain10k
6.397, prior10k 8.276. Four-future search CPU is 0.587/0.622/3.279/3.275s
for the Silver conditions; CTM expectation is 0.0795ms, with different timer
scopes. Prior-minus-plain HP/death contrasts are −0.286/+2.083pp at 2k and
+0.495/−2.604pp at 10k. The cost/prior effects remain descriptive and mixed;
two early Act 1 sources carry half the fixed equal-source weight, and only
one source has Act 3 coverage. No population winner, optimal budget, training,
OOC decision-value or promotion conclusion follows. Plain2k is an inexpensive
candidate for a subsequent selective Silver decision-value audit, not a
qualified teacher replacement.

The prospective [larger-study contract](../../experiments/evidence/a20_teacher_comparison_20261014/PROTOCOL-LARGE.md)
compares the calibrated A20 CTM with plain2k and gen6 E prior2k on 32 fresh
source clusters and 16 paired futures per fight. Eight fixed sources also
compare both 10k settings. Source-cluster bootstrap intervals and explicit
later-act coverage gates supersede pilot-only point estimates for this new
panel; the pilot remains preserved separately. The old uncalibrated CTM RMSE
does not describe the calibrated manifest. This contract makes no training,
OOC decision-value, gameplay or default-promotion claim.

The [completed larger study](../../experiments/evidence/a20_teacher_comparison_20261014/gen6E-large-1/RESULTS.md)
(§482) is **DESCRIPTIVE_COMPARISON_MEASURED**: 32 sources, 147 matched fights,
5,696 forecast replays, all controls/custody/progress/caps pass. Main later-act
coverage passes (17 Act 2 boss / 13 Act 3 boss sources). Equal-source HP RMSE
is CTM 12.017 [10.441,13.511], plain2k 11.853 [10.011,13.606], prior2k
11.599 [9.692,13.396]; all paired main fidelity intervals include zero.
Neither superiority nor equivalence is established. Gen6 E2k has a nominal
paired controller benefit: +0.796 [0.247,1.348] RAW HP and −0.921
[−1.784,−0.068]pp death, for +0.00597s/fight search CPU. The eight-source
10k subset has 31 states but only two sources at each later boss; its
28.6–29.6s/16-future forecast cost is about 5.4–5.6× the 2k conditions,
with incremental controller benefit unresolved. **Inference:** retain CTM
for bulk evaluation and nominate gen6 E2k for a selective OOC decision-value
audit; do not infer training-teacher qualification or increased run wins.
Total CPU including excluded canary was 5,074.70s; largest source 918.11s
under the 1200s cap. Earlier attempts remain separately preserved and excluded.

The subsequent [selective MAP-choice audit](../../experiments/evidence/ooc_selective_silver_audit_20261014/run-1/RESULTS.md)
(§483) is **INVALID_OR_INSUFFICIENT**: the excluded canary completed two roots
with exact source and baseline controls, but provenance hashing utility children
left0.011785s outside itemized child CPU settlement. The analyzer rejected it;
the eight-source cohort never launched. A narrow tested accounting repair
records measured utility-child CPU inside unchanged caps and tolerance.
The failed canary remains excluded/invalid, without a decision-quality result
or retry. The first matched CTM arm also hit4096 paired futures at0.474× Silver
cost, leaving matched compute unresolved. A newly authorized freeze/canary
must precede future cohort execution; no training or default change follows.

The authorized [renewed E2500 audit](../../experiments/evidence/ooc_selective_silver_audit_20261014/run-2/RESULTS.md)
(§484) has a valid fresh canary with exact provenance CPU settlement, but an
**INVALID_OR_INSUFFICIENT** cohort. Both initially dispatched sources fail:
one Act2 Silver evaluation and one Act3 plain10k reference, normal child exit125
with the underlying exception erased. Six remaining sources never launch.
No teacher-quality conclusion or gen6-specific attribution is supported.
The audit-only fork callback now transports bounded errors and retains failure
cost/candidate/future metadata, with real seed-free tests. Original data and
verdict stay sealed. A later exact-prefix replay of the two failed sources
[found the cause](../../experiments/evidence/ooc_selective_silver_audit_20261014/run-2/ROOT_CAUSE.md):
the audit sampler rejected a played Discovery (`undefinedBehaviorEvoked`) as a
health failure. With that fixed, the authorized
[run 3](../../experiments/evidence/ooc_selective_silver_audit_20261014/run-3/RESULTS.md)
on fresh seeds completed: Silver8 beats the baseline OOC MAP choice on the
plain10k-Silver surrogate reference (+0.0225 [+0.0064,+0.0404], 8 sources,
15 roots). CTM rescoring with up to 4096 futures reaches nearly the same
(Silver8−matched +0.0038, interval includes zero) at about 0.6× the CPU, so a
compute-matched Silver advantage is not shown. The reference is plain10k Silver
and may share Silver's biases. Pre-ADR-0035/0036 Silver.
No training/default promotion.

On 6,750 real fight entries (256 fresh runs), forecasting the exact-10k Silver
outcome, four low-sim Silver playouts under that partially redrawn RNG beat the production
CTM stack on post-combat HP (RMSE 8.5 vs 11.7; biases −2.6 and +2.3) and on every
post-combat field (potions, relic counters, max HP, gold, deck), and tie it on
deaths. The CTM costs 0.6 ms per forecast, versus 64 ms per prior-256 playout
and 23 ms per prior-64 playout. No default changed; the open questions are the
Run 2 retrained CTM on the same states and a matched-CPU OOC MCTS gameplay test
([§408](../../experiments/ledger-06.md), `one_combat ctmsilvergen`; its "production CTM" arm stays
pinned to the pre-#418 stack after the #418 swap, so §408/§410 reproduce).

Both follow-ups ran. The Run 2 (Path B) CTM is clearly better than production on the same states
(post-combat HP RMSE 9.1 vs 11.7, bias +0.2, better deaths and potions) but still behind four prior-256
playouts on HP after act 1 and on every non-HP field ([§410](../../experiments/ledger-06.md)). Inside live
OOC MCTS a Silver combat resolver (64 sims + prior per imagined combat, research-only
`STS_OOC_MCTS_COMBAT_RESOLVER=silver`) was not detectably better at matched simulations (+3.1 pp, 10x the
MCTS CPU) and pointed worse at matched CPU (−8.6 pp [−17.2, 0.0]) on 128 pairs; no MCTS arm beat MCTS off
([§411](../../experiments/ledger-06.md)). The CTM stays; its value is speed.

**Opening hand and first-search screens (ledger §529, #460, 2026-10-18).** On the Stage-4 A20 corpus an
XGBoost outcome model gains nothing measurable from the realized opening hand (death log loss +0.00015
[−0.00025, +0.00057], HP-lost MSE −0.25 [−0.62, +0.15] of 129), and averaging over sampled hands is slightly worse,
so an opening-hand latent is not worth a CTM schema change for OOC MCTS (the OOC tree would not get wider either: its
chance-node width depends only on visits). The endpoint distribution of the first 10k Silver search of a fight is a
biased forecast on 1,048 A20 fights compared with the calibrated A20 CTM: death Brier 0.063 vs 0.026 and about
12 HP too pessimistic on wins, although Silver sees the hand. On the CTM's post-heal scale its spread matches the
CTM's once the bias is removed (RMSE 12.07 vs 11.97; log score −0.13 [−0.25, −0.01]), so a bias-corrected Silver
label is not ruled out (Inference), at ~400x the CPU.
