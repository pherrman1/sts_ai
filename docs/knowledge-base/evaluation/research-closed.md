# Research archive: parked and closed lines

Last verified: archived 2026-11-30 (moved, not re-verified); per-section dates are in the [former page stamp](research-archive-2026-10.md#former-last-verified-stamp).

Moved verbatim from [current-research.md](current-research.md) on 2026-11-30 (refactor package D2); results, verdicts and links are unchanged. Headings are the original ones, so words such as "current", "active" or "recent" in them describe the state when each section was last verified, not today. Present status lives only in [current-research.md](current-research.md).

Scope: the former "Parked lines" and "Closed / rejected lines" sections. A parked line is reopened by adding it to the active list in [current-research.md](current-research.md) with a new pre-registration.

## Parked lines

### Semantic OOC confirmation and first frozen scorer

The fresh 1,024-decision confirmation at merged producer `a6c2abb` is
**SEMANTIC CONFIRMED for the frozen probe on the natural, reward-dominated
mixture**: semantic macro pairwise is 0.5732 versus primitive 0.5304, paired
95% difference interval [0.0293, 0.0561]. Mean regret is slightly lower but
uncertain; formal regret noninferiority and all-family superiority are not
established. SHOP's earlier weakness was not reproduced, while EVENT remains
an adverse, uncertain slice. No runtime policy or production model changed.

The same fights yielded 7,652 combat rows with zero additional Silver
simulations. **COMBAT LABELS ADEQUATE** passes the inherited row-count screen:
348 nonambiguous deaths, including 48 test rows. Those test deaths represent
only 10 source groups; one contributes 19 rows, so independent loss coverage
remains limited. The subsequent counterfactual combat-evaluator feasibility
study is recorded separately in [ledger-06 §219](../../experiments/ledger-06.md):
it is promising for survival and winning HP but inconclusive on the loss tail,
and is not deployed. The bounded comparison then trained the prespecified
factorized-XGBoost, direct-signed-XGBoost, source-balanced-XGBoost, and compact
multitask-MLP finalists. It found **NO CLEAR MODEL IMPROVEMENT**: the best
tuned factorized finalist was slightly worse than the frozen baseline on TEST,
and every conditional loss model remained at or above the trivial death-mean
baseline. The larger-capacity fits improved TRAIN without improving held-out
value, which is a capacity-not-the-bottleneck signal under this corpus. The
comparison packet was corrected after independent review for its Brier
bootstrap, NN direct-head selection, and truth-tied concordance; the corrected
analysis still reaches the same conclusion. No runtime model, Silver
replacement, or gameplay qualification is authorized. See [ledger-06 §§218–222](../../experiments/ledger-06.md), the [coverage packet](../../experiments/evidence/semantic_combat_confirmation_2026-09-10.json),
and the [model-comparison evidence](../../experiments/evidence/combat_evaluator_model_comparison_2026-09-10.json).

The first offline semantic action scorer is now frozen and passes its fresh
model holdout: training on the 1,024 development decisions produced 1,831
features (1,017 state plus 814 semantic action), and the untouched
993024–993151 cohort contains 128 decisions and 935 rows with zero validator
failures. Semantic macro pairwise is 0.5550 versus primitive 0.4903 and the
state-only null 0.5000; mean selected regret is 0.0430 versus primitive
0.0451. The paired 5,000-replicate 95% interval for semantic-minus-null
pairwise is [+0.0113, +0.0989]. This is an **offline model pass**, not a
runtime, win-rate, or production-compatibility result. Compound-containing
decisions (12) and EVENT (8) remain small/noisy slices; the semantic compound
regret point estimate is worse than primitive despite better pairwise ranking.
No runtime policy or C++ model export changed. See [ledger-06 §220](../../experiments/ledger-06.md)
and the [frozen model evidence packet](../../experiments/evidence/semantic_ooc_model_v1_2026-09-10.json).

### Silver CPU optimization qualification

The exact-search CPU pass has a bounded local pilot at implementation
`f8873cd`: diagnostic gating, exact widening/UCB shortcuts, and compact sorted
status storage preserve the checked labels and search traces. GCC PGO is
available as an opt-in build experiment. Broader production qualification remains parked. The compact chance-node
follow-up at `255d8f1` now separates reusable decision-state storage from
logical node bookkeeping: the local three-seed pilot reduces peak RSS by
7.3–17.6% with essentially unchanged CPU cost. This is a memory improvement,
not a demonstrated additional CPU speedup. New PGO profiles would be required
for the changed source/layout. See
[the original CPU evidence](../../experiments/evidence/silver_exact_search_2026-09-10.json),
[the storage evidence](../../experiments/evidence/silver_chance_storage_2026-09-10.json),
and [ledger-06 §§215–217](../../experiments/ledger-06.md).

The direct final-layout confirmation against current main `3bec0b1` at frozen
PR head `4224c03` meets the predeclared 5% aggregate CPU bar: 6.32% lower CPU
with PGO off and identical matched labels/telemetry. This is a three-seed,
two-repeat selected-workload check, not broad qualification. See the
[final-layout packet](../../experiments/evidence/silver_final_layout_ab_2026-09-10.json).
The earlier PGO result still belongs to its earlier source revision.

The follow-up chance-replay diagnostic is **mixed and parked**. On the real
Silver chance-selection path, weighting capped replay by fresh-generator
multiplicity lowered synthetic value RMSE by roughly 21–43% at budgets 32–512
across 50/50, 80/20, deduplicated, and 16-state high-entropy fixtures, but it
reduced close root-action accuracy on the 0.60-versus-0.58 fixture from
76.6–78.9% to 71.1–73.4%. The treatment remained default-off and no gameplay
screen was originally authorized. At the user's explicit request, a follow-up
32-seed gameplay screen then ran at 1,000 simulations per root: A won 19/32
seeds versus B's 15/32. B's mean floor was slightly higher (47.47 versus
46.53), but it had more lost fights (17 versus 13) and five A-win/B-loss
disagreements against one A-loss/B-win. This is unfavorable on wins and does
not qualify the treatment at 1,000 simulations. A requested 10,000-simulation
follow-up on the same seeds then reversed the small-screen direction: A won
19/32 and B won 22/32, with B also higher in mean floor (49.28 versus 47.47),
ending HP (30.31 versus 28.53), and lower in fights lost (10 versus 13).
This is an encouraging budget-interaction signal, but the initial 32-seed
result alone did not qualify B. The fresh 32-seed block met the
predeclared +4 net paired-win escalation trigger, so a second fresh block was
run. Across 64 fresh seeds, B won 46 versus A's 41, with 9 A-loss/B-win
versus 4 A-win/B-loss disagreements (net +5); B's mean ending HP was 38.91
versus 30.83 and fights lost were 18 versus 23, at a mean cost of 47.28
seconds per run. This is a 64-seed signal supporting a proper promotion test,
not a production qualification; the default remains A and no parameters were
tuned between screens. See
[ledger-06 §§223–226](../../experiments/ledger-06.md),
the [synthetic raw matrix](../../experiments/evidence/silver_chance_frequency_2026-09-11.csv),
the [1k paired gameplay rows](../../experiments/evidence/silver_chance_gameplay_screen_2026-09-11.csv),
the [prior 10k paired gameplay rows](../../experiments/evidence/silver_chance_gameplay_screen_10k_2026-09-11.csv),
and the [10k 64-seed aggregate](../../experiments/evidence/silver_chance_gameplay_screen_10k_fresh32-95_2026-09-11.csv).
The experiment-only runtime flag, fixture executable, and searcher hook were
removed before merging the evidence; no B implementation or opt-in runtime
path remains.

The separate §349 rollout-cost candidate tested an early energy rejection (A)
and rollout-only unsorted unknown piles (B). A preserved deterministic outputs
but had no speed gain and was reverted. The original instrumented fixed-work
screen measured about 11% lower B CPU, but its reported 35/59-versus-40/59
action comparison was invalid: control's 1k search was a prefix of its same-seed
10k teacher, while B mapped the same RNG values to different cards. Those
counts are withdrawn as a quality result, not evidence of a B regression.

The planned independent-teacher DEV follow-up is complete under the disclosed
execution seed transform. An evidence audit found that its helper used
`teacher/NN` and `arm/NN` hash path components, while the committed protocol
specified `teacher-NN/NN` and `arm-NN/NN`; no durable pre-run amendment was
retained. All identities remain deterministic and pairwise distinct per root,
but exact preregistration fidelity is unresolved (details are in the follow-up
packet). B remains explicitly default-off. On 52 roots with teacher-majority
consensus, matched fixed-work first-action agreement was 54.3% control versus
58.7% B, a paired
mean of `+4.3 pp` with a root-cluster 95% interval of `[-1.4,+10.1] pp`. The
non-negative mean triggered a conditional 1,000-control/1,100-B
equal-time-equivalent screen, which measured 54.3% versus 61.5% (`+7.2 pp`,
95% interval `[+1.0,+13.5] pp`). Four uninstrumented 1k CPU pairs measured
mean user CPU of `0.740 s` control versus `0.675 s` B (`-8.8%`), with B lower
in all four pairs. These are DEV first-action and local CPU signals; no
complete-combat gameplay, holdout, or default qualification was run. A separate
instrumented profile estimated `getIncomingDamage` at 2.6% inclusive, so no
fragile cache was implemented. Chance duplicate counters were exposed by
category, but exact support exhaustion was not established. B remains
experimental and is not qualified for promotion. See [ledger-06 §349](../../experiments/ledger-06.md),
the [corrected follow-up protocol](../../experiments/evidence/silver_rollout_cost_20260924/review_followup/PROTOCOL.md),
the [follow-up results and raw evidence](../../experiments/evidence/silver_rollout_cost_20260924/review_followup/README.md),
and the [complete rollout-cost packet](../../experiments/evidence/silver_rollout_cost_20260924/README.md).
The native Silver analogue (draw pile only) was rejected at its profile
gate: removable rollout-only sort work is about 2% of native search CPU
([ledger-06 §350](../../experiments/ledger-06.md)).

### Whole-Act OOC evaluator

The corrected evaluator passed its serial/parallel and worker-coverage canary,
but the full corrected run was aborted after about 88 minutes because
occurrence-level exact-state evaluation expands to roughly 164,800 combat
cells. No valid scientific result exists; the line is parked pending either a
cheaper decision-relevant evaluation design or explicit authorization for the
required compute. See [PR #111](https://github.com/pherrman1/sts_ai/pull/111),
[ledger-06 §213–§214](../../experiments/ledger-06.md), and the
[current evaluator contract](../architecture/out-of-combat.md#offline-whole-act-encounter-distribution-evaluator).

### Encounter-marginalized strategic labels

Matched M1 encounter-marginalized labels did not separate from M0 fixed-world
labels at 2,000 source seeds and remained below deployed V4 on the corrective
same-block calibration. Further scaling is not justified without a new premise
that identifies the binding label, controller, feature, capacity, optimization,
or horizon constraint. See the
[maintained synthesis](../research/ooc/encounter-marginalization.md) and
[ledger-06 §168–§169](../../experiments/ledger-06.md).

### Silver reuse-cap scaling

Active-pool accounting causally removed the sticky allocated-cap reroot failure,
but did not establish agent value and exceeded the runtime limit; allocated
accounting remains the default. The next narrow question is whether cap-fallback
decisions improve against a high-budget fresh-root reference, not a promotion
gate or runtime optimization. See the
[frozen evidence](../../experiments/evidence/silver_reuse_cap_scaling_2026-08-26.json)
and [ledger-06](../../experiments/ledger-06.md) (search for "Silver reuse-cap
scaling experiment").

### Searcher3 belief filtering and rejuvenation

Closed: Searcher3 was removed (ADR-0019).

Exact real-observation filtering is semantically promising but remains opt-in;
persistent transfer is not in the executable, and single-child AI_RNG
rejuvenation stayed mixed/inconclusive with possible downside tail risk. A new
action/quality confirmation with an explicit downside rule is required before
promotion or broader rejuvenation work. See the
[belief-state synthesis](../research/combat-search/belief-state.md) and
[ledger-06](../../experiments/ledger-06.md) (search for "AI1 single-child
confirmation").

### Searcher3 particle count

Closed: Searcher3 was removed (ADR-0019).

128 particles remains directionally promising but unconfirmed; 64 remains the
default. The next justified action is a full-block confirmation on the current
stack before studying a particle-by-simulation interaction. See the
[particle-budget synthesis](../research/combat-search/particle-budget.md) and
[ledger-01 particle-count sweep](../../experiments/ledger-01.md).

## Closed / rejected lines

### Explicit K1/H1 OOC action selection

K1 exact-10k and H1 were selected as the economical clean-label schedule and
the issue-19 pipeline passed its health pilot, but the resulting explicit
one-combat planner lost its preregistered action-selection screen against V4.
Do not proceed to planner productionization, tuning, replacement-corpus
generation, or training from this result. See
[ledger-06 §207–§212](../../experiments/ledger-06.md), the
[pipeline-health evidence](../../experiments/evidence/ooc-clean-pilot-healthy-2026-09-01.json),
and the [planner evidence](../../experiments/evidence/ooc-v4-h1-explicit-planner-2026-09-02.json).
The closed `ooccleanpilot`, `oocv4h1collect`, and `oocv4h1ref` implementation
was removed after the evidence was preserved; the separately parked whole-Act
evaluator remains available.

### Phase-13A counterfactual teacher-strength audit

The corrected H=8 reference rejected the high-confidence M0 improvement
signal. It did not distinguish teacher/target failure from model-learning
failure, and no new labels, threshold tuning, or gameplay gate was justified.
The collector and short/reference evaluator modes were removed after their raw
evidence was preserved in
[`phase13a-teacher-audit`](../../experiments/evidence/phase13a-teacher-audit/)
and [ledger-06 §173](../../experiments/ledger-06.md).

### Silver root allocation and learned action guidance

Earlier lower root exploration, Sequential Halving, progressive unpruning,
hard candidate pruning, learned ordering, and grouped/rank-4 visit-PUCT priors
produced no stable promotable advantage; ordinary c=25 remains the default.

Per-context search constants (#400 Stage 1, ledger-06 §369) are
**`ADAPTIVE_SEARCH_PARAMS_NOT_JUSTIFIED`**: across 3,360 replayed fights, choosing
exploration/widening per room class × act beat the best global arm by only
+0.0044 signedOutcome per fight (CI [-0.0003, +0.0089]), and no tested arm
(exploration 12.5/50, widening alpha 0.40/0.65) beat the defaults globally.
No per-combat controller is built; revisit only with a learned prior.
Splitting the widening constants by chance-node category (ledger-06 §518, A20,
gen-6 prior at 2,500 simulations, 3,043 paired fights: end-turn wider, other
nodes narrower, and spire-mentor's constants) is NOT_SHOWN on all three
contrasts, with score CIs within ±1.8; the shared defaults stay.
Per root (ledger-06 §526, A20, 5,954 probed roots on 52 smoke seeds, regret of the 2,500-simulation pick
against two independent 20k references): no constant setting differs from base on average, per-root heterogeneity
is not shown once selection and scoring use different references (oracle per-root choice 0.032 [−0.014, +0.079],
against 0.124 for 4x simulations), and LightGBM on cheap root features (act, room, turn, HP, actions, energy, hand,
monsters, base visit share) recovers nothing, so no per-root parameter controller is built.

The complete frozen internal-node finite FPU screen is **`INTERNAL_FPU_INCONCLUSIVE`**.
At the preregistered root metric, 1k CONTROL agreed with 10k CONTROL in 45/64
cases while 1k FPU agreed in 39/64; among 22 1k CONTROL/FPU disagreements, FPU
moved toward the 10k CONTROL reference 6 times and away 12 times. Full 1k and
10k `hard64-dev` cohorts were accepted 64/64 per arm, but whole-combat
nodes/wall/simulation totals are trajectory-confounded after root divergence.
The fixed FPU formulation remains unchanged and is not a production default;
park this particular formulation pending a new hypothesis. Do not tune,
promote, spend holdout budget, or run gameplay qualification from this result.
See
[ledger-06 §332](../../experiments/ledger-06.md) and the
[complete internal-FPU evidence packet](../../experiments/evidence/silver_internal_fpu_20260921/README.md).

The later six-arm root-mechanism replay was a **single-source-seed offline
signal**, not a multi-seed confirmation: informative Teacher-A visit PUCT
beats uniform PUCT (`C-E` mean B-regret delta `-0.412311`, 95% CI
`[-0.717735,-0.139643]`), while uniform PUCT loses to ordinary UCT (`E-A`
`+0.352288`, 95% CI `[+0.092162,+0.653903]`). Informative PUCT versus ordinary
UCT is near zero (`C-A` `-0.060023`, CI crossing zero). Root bootstrap units
were correlated decisions from source seed `0`, so current classification is
**`ROOT_GUIDANCE_INCONCLUSIVE`** and multi-seed confirmation is required. Do
not train a policy, run gameplay, or change the default from this result.
See [ledger-06 §303](../../experiments/ledger-06.md) and the
[six-arm replay evidence](../../experiments/evidence/silver_root_mechanism_2026-09-17.md).

A visit-weighted T20 ensemble of A/A2 versus an independent J50 ensemble of
B/B2 also fails the zero-search screen: top-action agreement is `44/64`, T20
mean J50-regret is `0.534197` versus `0.495031` for original A, and the known
harmful root remains misranked. The proposed ensemble ordering arm is therefore
not run. See the [ensemble audit](../../experiments/evidence/silver_root_teacher_ensemble_audit_2026-09-18.md).

The replacement target premise has now passed its fresh-population audit.  On
32 hash-selected roots from 16 fresh source seeds, an independent eight-by-5k
forced-action ensemble improved over same-root Teacher-A under a disjoint
eight-by-10k judge: mean J-regret delta `-0.328487`, source-seed-clustered 95%
CI `[-0.727297,-0.038122]`; corrected pairwise-concordance delta `+0.119398`,
CI `[+0.062275,+0.194979]`.  Tail and stochastic-action gates also passed.
The evaluator was corrected to retain original-root effective-gold/max-HP
victory utility; rerunning the same frozen roots left regret, selections, tails
and every gate unchanged.  This is a **fresh-population target signal**, not
authorization to train a model.  No model, replay integration, gameplay, or
default change is qualified.  The separate known-harmful-root regression is
still outstanding
because the exact frozen snapshots were unavailable; do not replace it with
recollected roots or interpret the primary pass as that regression.  See
[ledger-06 §321](../../experiments/ledger-06.md) and the
[forced-action evidence](../../experiments/evidence/silver_forced_action_target_2026-09-19/README.md).

The frozen `SilverPriorNetV1` T2/seed-20260922 candidate passed its one-time
LOCKED_TEST expected-regret gates: on 1,494 held-out L roots the model-minus-
uniform delta was `-3.23423` (95% source-seed CI `[-3.53464,-2.93676]`), and on
64 preselected J roots it was `-2.89553` (`[-3.58717,-2.26012]`). The L target
itself improved locked-J regret over uniform by `4.11938` points; the student
recovered 70.29% of that soft-prior headroom. This is frozen offline
generalization evidence, not gameplay qualification or default promotion.
LOCKED_TEST is consumed and must not be used for tuning; the evaluator command
is now disabled for every output path. A bounded root-replay mechanism screen
then evaluated the frozen T2 prior on 64 preselected VALIDATION roots. The
L-target oracle beat uniform PUCT (`-0.26776`, 95% source-seed CI
`[-0.56135,-0.07144]`), while learned-minus-uniform crossed zero
(`-0.03390`, `[-0.11794,0.03651]`) and learned-minus-ordinary-UCT also
crossed zero (`+0.05916`, `[-0.28676,0.37000]`). Its predeclared
classification is **`LEARNED_PRIOR_SEARCH_HEADROOM_NOT_CAPTURED`**: root PUCT
has usable headroom on this development population, but the learned prior did
not capture it. Stop the deployment line based on this mechanism screen. A
separately requested downstream whole-run gameplay diagnostic was subsequently
allowed; that authorization does not revise this screen or establish
deployment. VALIDATION was used for model selection, so this is a mechanism
screen rather than fresh generalization evidence. No gameplay or default
search changed by the offline experiment. See the [root-replay packet](../../experiments/evidence/silver_prior_root_replay_20260923/README.md),
the [ledger-06 result](../../experiments/ledger-06.md), and the
[locked-test evidence packet](../../experiments/evidence/silver_prior_locked_test_v1_20260922/README.md).

The separate pre-review gameplay integration smoke used two explicitly
reserved, non-scientific seeds. The corrected parser sums every combat record:
all four runs completed; treatment telemetry recorded 901 prior evaluations
and 901 root-PUCT decisions total with zero surface failures, while control
made no model calls. Treatment mean inference latency was 6.679 ms/call and
6.930 ms/call on the respective seeds. The legacy logs lack raw per-call
samples, so exact pooled median/p95 are unavailable. Their CSV metadata reports
executable SHA `1dc14cef9f5b6602fe84bd2a266347757245d78c`, not the then-current
candidate `fb9e0cf9510ac612fdc3f521076ca093d1fb55b5`; this is working-tree
integration evidence, not candidate-SHA evidence. The user's 5 ms waiver
allowed the bounded smoke to complete. This confirms runtime execution and
retained reroot operation only.
The subsequent user-authorized full-run online screen completed the frozen 32
paired seeds `24100000..24100031` at reviewed source
`57a824349fd99c917cf22d67e929a8630f001a9d`, exact binary/model hashes, and
fixed project-fair A0 / 1,000-simulation settings. CONTROL won 21/32 and LEARNED
15/32; the paired table was 1 learned-only, 7 control-only, 14 both-win, and 10
both-lose. The `-6` net discordant count yields the preregistered
**`ONLINE_LEARNED_PRIOR_UNFAVORABLE`** classification; paired win-rate delta is
`-18.75 pp` (95% bootstrap CI `[-34.375,-3.125] pp`), exact two-sided p is
`0.0703`. Treat this as the bounded screen's classification, not conventional
statistical significance or broad model invalidity. It does not qualify or
promote a default. The offline `LEARNED_PRIOR_SEARCH_HEADROOM_NOT_CAPTURED`
result remains unchanged. See the [complete online packet](../../experiments/evidence/silver_prior_online_screen_20260923/README.md)
and [ledger result](../../experiments/ledger-06.md).

### Combat leaf/model variants

Raw deep-search utility targets, repeated DAgger, residual correction, sampled
terminal-endHP relabeling, and the initial DeepSets combat VNet failed to
improve the recorded online gates or failed under MCTS distribution shift.
Reopen only with a new premise. See the
[leaf-evaluation synthesis](../research/combat-search/leaf-evaluation.md), the
[model-alternatives synthesis](../research/combat-models/pvnet-and-alternatives.md),
and [ledger-06 §157–§158 and §166](../../experiments/ledger-06.md).

### Prior rollout leaf variants

K-rollout, one-turn bootstrap, policy-filtered rollout, and related variants
were null or negative. Reopen only with a new premise; see the
[leaf-evaluation synthesis](../research/combat-search/leaf-evaluation.md).

### Silver terminal/value audit

The bounded 20-source development audit following PR #260 is
**`TERMINAL_REWEIGHT_HEADROOM_INSUFFICIENT`**. It replayed 247 preserved
leaves with 32 paired SimpleAgent continuations each and added an exact raw
`SilverTerminalValueFeatures` decomposition of the current terminal utility.
The constrained compatible reweight worsened cross-fitted Teacher-A regret
from `1.51332` to `1.71113`; the untied diagnostic also failed to improve
regret (`1.61666`) after corrected nested source-grouped lambda selection.
Teacher B worsened for the compatible arm, and the corrected
source-clustered baseline-minus-candidate interval was `[-0.46891, 0.00000]`.
Against an optimistic zero-regret ceiling, the compatible arm recovered
`-13.07%` of the baseline gap; its development-only fit also left 48/75
ordinary-loss leaves at or above the minimum victory value. The preserved
corpus omits act, HP-band, and source-rollout-length metadata, so those
subgroup diagnostics remain unavailable rather than inferred.
This measures fixed rollout trajectories against the existing Silver objective;
it is not a claim that Teacher A/B are the true game objective.

The result is not a 100-source development qualification or an external
holdout: the committed #260 expansion/locked prefix rows do not include
replayable leaf wires, so they were not silently reused as terminal-feature
data. No fresh holdout, hard64 replay, live gameplay, production override, or
default promotion is authorized by this result. The current next target is
continuation trajectory/policy quality. See [ledger-06 §330](../../experiments/ledger-06.md)
and the [terminal/value audit packet](../../experiments/evidence/silver_terminal_value_audit_20260921/README.md).

### `v_win` terminal-pricing audit

The tracked compact win model is **`VWIN_W1_NEEDS_SMOOTHING`** under the
pre-registered W1 input-readiness thresholds. In 128 project-fair Silver
E2c-v2 seeds, 63.77% of RAW HP sweeps were monotone (95% seed-bootstrap CI
60.18–67.35%), below the 95% requirement; median longest flat run was 5 HP,
within the 10-HP limit. HP slope and held-potion value were positive with
intervals above zero in all three acts. This does not establish gameplay
quality or runtime suitability, and no lookup table or runtime change was
made.

The first collection process left 93 row-bearing seeds without final
aggregate health/quarantine counters; the remaining 35 seeds have complete
sidecar accounting. E2c emits rows only for runs passing `trainingRunValid`,
which rejects unresolved runs and simulator-health failures; each of the 93
represented seeds passed that predicate. The missing sidecar still prevents reconstruction of attempted/completed
counts or any unrepresented quarantines, and the interruption cause is unknown. Telemetry
`prior_model_loaded=0` measures the optional Silver learned root prior, which
was off by default, not the separate compact policy trees. Compact-policy load
status is **Unverified** from retained logs. A separate 600-row Python/native
parity gate passed exactly. Calibration was weakly powered and underpredicted
the cohort's observed run-win rate; zeroing the hidden-future fields passed the
rank-correlation threshold but can be out-of-distribution.

The pre-collection inventory found vrich and the named rest/path/card
counterfactual files absent from the checked local checkout/worktrees. The
ledger-referenced E2c GCP path is not mounted on this host; current remote
existence and historical dataset byte sizes are unverified. Under the
specified zero-hidden-future sensitivity, per-act HP slopes were
0.000675/0.002274/0.002355 probability per HP and held-potion equivalents
were 15.59/13.55/4.45 HP; those fair-regime values are OOD-prone. The packet
contains the artifact inventory and interval table.

W1-relevant interpretation: only a monotonically smoothed HP curve remains a
candidate `v_win` input, and only for non-act-boss victories. Silver's native
evaluator prices A0 act-boss wins after healing HP to max; the boss
`s_HP_span` median POST/RAW ratio is 0.7833, so the win-tree slope shifts about
22% across that boundary. Near realized HP, 14.5–21.6% of rows by room type
have a drop above 0.005 within ±20 HP, and the 95th-percentile largest drops
are 15–29 HP-equivalents. Gold is a possible secondary input, but its corrected
mean/median is only 0.23/0.10, 0.06/0.03, and 0.04/0.00 HP-equivalents per gold
across Acts 1–3. Held-potion mean/median values are 4.5/1.5, 4.3/1.7, and
4.8/0.6; max-HP-only values are 0.61/0.31, −0.06/0, and −0.48/0. Potion-type
and max-HP prices are not usable terminal prices. RAW-row AUC is 0.708 and
first-row-per-seed AUC is 0.638; with 128 seeds discrimination is weak, and
the model underpredicts cohort run-win rate.

The fair-regime rank-correlation gate does not validate price levels; act-level
potion HP-equivalents change by factors 2.31, 2.01, and 0.66 from recorded to
zeroed hidden fields. In Q4, the `curHp` coefficient interval excludes zero
(`−3.36e−4` per HP), about 17% of the mean `s_HP=0.00195`, so RAW-to-POST HP
pricing differs across states although the formal gate passed through low
`R²`.

For A4, the adjacent-floor, same-act drop proxy classified all 147 unmatched
full-belt rows with known drops as potion drops, with no classified unmatched
residual. RAW belt capacity was full in 15.3% of matched rows and 95.3% of
unmatched rows. One matched full-belt drop is explained by Potion Belt (`r159`)
increasing capacity before the potion choice; 216 unmatched rows remain
unclassified. The belt was full in 759/3,069 RAW rows (24.7%); among 301
full-belt rows with classifiable adjacent-floor status, 148 (49.2%) had a
potion drop. The run policy takes a potion only when a slot is available and
has no discard/swap path. This supports the conditional behavior in the current
full-run reward chain:
when capacity remains full through the potion decision, the dropped potion is
not claimed or swapped. E2c `captureE2cPost` returns while
gold, relic, or potion rewards are pending, so an unclaimed potion also blocks
POST capture. The proxy-confirmed minimum is 147/3,069 = 4.79% (4.8%) of RAW
fights. If all 199 unmatched full-belt rows with unknown proxy status also
represent forfeited drops, the code-path upper count is 346/3,069 = 11.27%
(11.3%). This is conditional, not an estimated rate; 17 unmatched
space-available rows show that other causes of missing POST exist, so the exact
cohort forfeiture rate remains unknown.

The current tracked 1,060-tree artifact contains counter-value splits on
multiple relic fields, contrary to the zero-split statement in historical
ledger §§109–110. The current enum maps r116 to Neow's Lament and r131 to
Thread and Needle. The historical run's exact model artifact is not
provenance-bound, so its result is not rewritten. See [ledger
§353](../../experiments/ledger-06.md) and the [complete evidence
packet](../../experiments/evidence/vwin_terminal_pricing_audit_20260924/README.md).

### `v_win` refresh implementation status (#334)

The opt-in `vwinrefreshgen` and `bossheadroom347gen` producers now encode the
accepted exact-10k/V4 data contract, deferred semantic siblings, victory-boundary
`WIN_RAW` capture, chosen-replay parity, and paired #347 boss-budget arms.
Revision 5 adds opt-in `DECISION` rows with public screen contents and semantic
candidates on source/branch trajectories, including sequential shop states and
compound selectors, for later #379 work. These rows are not used to train #334.
The bundle validator and Stage-1 paired-bootstrap analyzer are implemented.
The A3 offline model tooling now supports strict mixed-producer corpus access,
TRAIN-only feature selection, validation-selected X1/X2/M1, mandatory selected-
checkpoint VALIDATION resource qualification, runtime/Git-bound one-time TEST
opening, clustered predictive/resource/sibling evaluation, and the X1
half-TRAIN data-sufficiency diagnostic. See the
[A3 operational contract](../operations/ooc-label-pipeline.md#a3-offline-model-training-and-evaluation).
This is tooling status: full candidate training and real TEST predictions
remain unopened pending independent review. Lookup-table fidelity, MCTS leaf
coverage/timing, and gameplay/default-promotion gates remain separate later
work. No result from the tracked model's §353 audit is changed by this tooling.

#397 Stage 1 (ledger-06 §371) classified the rich `v_win` state: only
`nextEliteId`/`nextFight0..2` are hidden future; the remaining V4-excluded
counts are public. Retraining the A3 X1 recipe without the four hidden fields
was `INCONCLUSIVE` (3-seed mean VALIDATION NLL 0.4458 versus 0.4485 with them),
with no sign the leak helps. XGBoost seed noise (~0.007-0.010 NLL) exceeds the
question's 0.002 materiality and the A3 X1 grid spread, so single-seed A3
selection should not be over-interpreted. The public-history/derived-probability
stages of #397 were tested on that baseline in §§374–376 and §378; no family was adopted.
Live (ledger-06 §434): the native fallback's use of the realized queue is not shown to
change wins; legacy 103/128 vs `STS_OOC_PUBLIC_FUTURES=8` 104/128, Δ +0.8 pp [−4.7, +6.3].
#396 Stage 1 (ledger-06 §418): removing the forward-map block from that
baseline was `INCONCLUSIVE` (+0.0050 NLL, CI includes 0, about twice the
retraining null), removing `bossId` also `INCONCLUSIVE` (+0.0012). Stage 2
richer map encodings are not pursued; no default is affected (heuristic
pathing, tracked `v_win_trees.txt` unchanged).
Stage 1b (§373) found the TRAIN mask already excludes every unreachable card,
relic and potion column. Stage 2 (§374): raw relic/event/encounter history
each worsened a 5-seed ensemble slightly (`INCONCLUSIVE`, none adopted);
Stages 2b–2d (§§375–376): Java-verified potion, rarity, next-elite,
next-hallway, ?-room and remove-price features gave no held-out gain (none
adopted); a monotone duplicate column alone shifted the ensemble by +0.0056
NLL, which bounds the method's resolution on this corpus. Event-eligibility
distributions were not built.
The A3 M1 MLP follow-up (§378) also found no qualifying family; relic
history (relics seen but not owned) is the one direction worth re-testing on a
larger corpus or in the replacement model.
#401 (ledger-06 §438) audited the tree value inputs on 78,643 A20 `strategicgen` runs: relics,
deck cards and HP carry most unique signal for both final floor and win. B0 and the A20 floor tree use
the hidden future-encounter fields (the A20 win tree does not), but a refit without the ten hidden,
queue and RNG-counter columns shows no detectable loss (floor +0.18 MSE [−0.08, +0.45], win −0.0005
NLL; refit noise about ±0.05–0.15 MSE). Adding the 12 forward-map columns, the only missing group
tested, cuts A20 floor MSE by 2.15 [1.80, 2.51] (win borderline). These are offline error changes on
the generator's own runs, not win-rate changes; the A0 refit on the #334 fragment resolves nothing.
No model or contract changed; the forward map is the recommended addition for the next A20 retrain.
#401 Stage 1 for the deployed learned models (ledger-06 §546, permutation on each model's own held-out split):
student_sel reads mainly the offered cards and `select_screen_type`; its `--extra-inputs` (relic counters, act,
deck misc) and the map node tokens contribute about nothing, and its value head is untrained (output about −0.03;
no search path reads it, only diagnostic annotations show it; it is to be trained in the AlphaZero loop). g7f_E reads the candidate card,
monster slots (intent, HP, id) and candidate action/targeting; gold, maxHp and pile counts are dead, and
most groups are about 1.5–3x weaker on Act-4 roots, where its CE is worst. The A20 fast CTM child prices survival mostly by act
and room type, then deck, HP, relics and encounter id; gold and several token side fields are ≈ 0. Descriptive
only; removal candidates need refit ablations.

The opt-in MCTS leaf-state trace remains outside this implementation until the
open #363 adapter/profile seam is available. No inference should be made from
the new OOC branch/action trace about leaf-state coverage or in-context
`v_win` latency. See the [collector and validation contract](../operations/ooc-label-pipeline.md#v_win-refresh-and-347-boss-headroom-collector).
