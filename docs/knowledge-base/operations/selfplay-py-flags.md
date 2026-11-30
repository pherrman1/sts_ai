# selfplay.py flags

Last verified: 2026-11-30 against main `b78188e` (`tools/az_bench/selfplay.py`, 148 `add_argument` calls) and ledger-06 §875 `FLAGS_CUR`.

## Purpose

Every command-line flag of `tools/az_bench/selfplay.py`, the trainer of the Gen-2
[Amber stack](../architecture/amber-stack.md), with its default, its value in the live run and its status.
Use it before changing, removing or defaulting a flag. Operating the run:
[amber-selfplay-run.md](amber-selfplay-run.md).

## How this table was made

The table is generated, not hand-written. Rows come from an AST scan of every `ap.add_argument(...)` in
`selfplay.py` `main()`, in source order. The columns are filled as follows:

- **Default** is the argparse default: `off` for `store_true` flags; `—` for none.
- **Live (§875)** is the flag's value in the §875 `FLAGS_CUR` block, with run-directory paths replaced by
  "PC path".
- **Status** is "live (§875)" when the flag is in `FLAGS_CUR`.
  - "live default" means the flag is not in `FLAGS_CUR`, so the live run uses the default. This assumes the
    PC wrapper adds nothing else (**Unverified**).
  - Other statuses come from the 2026-11-30 refactor inventory, which records its evidence in the Evidence
    column, mostly as ledger §s: "bench/probe", "diagnostic", "off, negative result", "off, never adopted",
    "test only".
- **Compat**:
  - **L** = the flag sizes or switches a replay-window array. It is an argument of the `Replay(...)`
    construction in `main`, so `--replay-load` refuses a window saved with another value (apart from the
    two migrations of §832).
  - **A** = some reader takes the value back from a checkpoint's saved `args`: `selfplay.py`,
    `amber_net.input_options_from_ckpt`, `infer_profile.py`, `capacity_probe.py` or `root_target_probe.py`.
    Removing such a flag needs those readers checked.
- **Help** is the first sentence of the flag's help text, cut to 150 characters. `selfplay.py --help` and
  the module docstring have the full text.

No generator script is checked in. To refresh the table, repeat the scan: parse `selfplay.py` with
`ast`, collect `add_argument` calls, and join them against `FLAGS_CUR` (`shlex.split` of the code line in
§875). Then update the "Last verified" line. The ledger records each flag's history: grep ledger-06 for the
flag name.

## Flags

| Flag | Default | Live (§875) | Status | Compat | Evidence | Help (first sentence) |
| --- | --- | --- | --- | --- | --- | --- |
| `--module-dir` | (required) | PC_PATH | live (PC wrapper) |  |  |  |
| `--out-dir` | (required) | PC path | live (§875) |  |  |  |
| `--seed-base` | (required) | `140000000` | live (§875) |  |  | first run seed (runs use consecutive seeds) |
| `--max-runs` | `-1` | — | bench/probe |  | bench and probe scripts in `evidence/amber_combat_gap_20261127/`, `evidence/leaf_rollout_mix_20261129/`; §861, §877-§880 |  |
| `--hours` | `24.0` | `168` | live (§875) |  |  |  |
| `--net` | `0.44M` | `0.44M` | live (§875) | A |  |  |
| `--ascension` | `20` | `0` | live (§875) |  |  | ascension of the runs (curriculum: the starting one) |
| `--curriculum` | off | on | live (§875) |  |  | raise the ascension by one once the Heart-kill rate at the current one reaches --curriculum-winrate over its last --curriculum-runs finished runs (... |
| `--curriculum-winrate` | `0.1` | `1.01` | live (§875) |  |  |  |
| `--curriculum-runs` | `10000` | — | live default |  |  |  |
| `--replay-save` | '' | PC path | live (§875) |  |  | directory: at the final stop the replay window is written there (with the final checkpoint's step), so --replay-load can continue with it (2026-11-... |
| `--replay-load` | '' | PC path | live (§875) |  |  | directory of a --replay-save window: loaded at the start when it exists, was saved at the resumed checkpoint's step and has this run's layout (--wi... |
| `--workers` | `11` | — | bench/probe |  | bench and probe scripts in `evidence/amber_combat_gap_20261127/`, `evidence/leaf_rollout_mix_20261129/`; §861, §877-§880 |  |
| `--games` | `700` | `180` | live (§875) |  |  | runs in flight per worker |
| `--full-sims` | `64` | `64` | live (§875) |  |  |  |
| `--fast-sims` | `16` | `16` | live (§875) |  |  |  |
| `--full-prob` | `0.25` | — | bench/probe |  | bench and probe scripts in `evidence/amber_combat_gap_20261127/`, `evidence/leaf_rollout_mix_20261129/`; §861, §877-§880 |  |
| `--full-candidates` | `16` | `8` | live (§875) |  |  | Gumbel root candidates m of a full move (sequential halving over ceil(log2 m) rounds; our choice, the Amber Eye page names no m) |
| `--fast-candidates` | `4` | `8` | live (§875) |  |  | Gumbel root candidates m of a fast move |
| `--hp-weight-combat` | `1.0` | — | live default |  |  |  |
| `--hp-weight-ooc` | `1.0` | — | live default |  |  |  |
| `--utility` | `floor-hp` | `amber2-root` | live (§875) | L A |  | H of the search: floor-hp = E[HP end of floor] / max HP; amber = Amber Eye's per-floor H, U = F + H; amber2 = Amber Eye's later utility (2026-11-20... |
| `--keyless-hp` | off | — | off, never adopted |  | floor-hp utility only (help); live uses amber2-root; no ledger entry for the flag | floor-hp: a keyless act 3 victory keeps H = HP / max HP (amber always does) |
| `--w-hp-floor` | `1.0` | — | live default |  |  | loss weight of the per-floor HP head (amber) |
| `--init-net` | — | — | bench/probe |  | bench and probe scripts in `evidence/amber_combat_gap_20261127/`, `evidence/leaf_rollout_mix_20261129/`; §861, §877-§880 | start from this checkpoint's weights (mismatched heads fresh; new counters) |
| `--init-counters` | — | — | bench/probe |  | §875 stage 3 (init-counters ckpt_1828683) and the distillation recipe | with --init-net: take the counters (step, trained, seeds_used, runs_done, ascension, ...) from this checkpoint, so run seeds, the replay window (--... |
| `--teacher-ckpt` | — | PC path | live (§875) |  |  | kickstarting (Amber Eye): a teacher net (checkpoint 'net') whose prediction is mixed into the training labels with weight --kickstart-mix; inferenc... |
| `--teacher-net` | `0.44M` | `1.2M` | live (§875) |  |  | the teacher's shape (amber_net.SIZES key or DxL) |
| `--kickstart-mix` | `0.0` | `0.5` | live (§875) |  |  | teacher weight lam in the labels: target = (1 - lam) * label + lam * teacher (policy, outcome, HP, per-floor HP). |
| `--keep-full` | `1.0` | — | bench/probe |  | bench and probe scripts in `evidence/amber_combat_gap_20261127/`, `evidence/leaf_rollout_mix_20261129/`; §861, §877-§880 | keep probability of a full-search position |
| `--keep-fast` | `0.0` | — | bench/probe |  | bench and probe scripts in `evidence/amber_combat_gap_20261127/`, `evidence/leaf_rollout_mix_20261129/`; §861, §877-§880 | keep probability of a fast-search position |
| `--max-fight-moves` | `400` | — | live default |  |  |  |
| `--max-pending` | `300000` | `0` | live (§875) |  |  | samples of unfinished runs held for their labels; above it keep probabilities shrink (<= 0: no cap, every full move is trained on, as Amber Eye; me... |
| `--compact-samples` | off | on | live (§875) | L A |  | Amber Eye's compact storage: samples waiting for labels and the replay window keep each run's distinct tokens once and refer to them by index (same... |
| `--replay-dict-tokens` | `8` | `3` | live (§875) | L A |  | --compact-samples: slots of the window's token dictionary per window sample (too few evicts early: the metric replay then stays below --window; rep... |
| `--compress-targets` | off | on | live (§875) | L A |  | with --compact-samples: Amber Eye's target compression in the replay window (EMA outcome targets 8-bit fixed point, nonzero interval only; per-floo... |
| `--replay-soft-bytes` | `64` | — | live default | L A |  | --compress-targets: target byte ring per window sample (64 holds a full 57-bin interval; metric replay_soft_bytes_mean) |
| `--replay-hp-runs` | `0.125` | — | live default | L A |  | --compress-targets: HP run ring slots per window sample (runs with fewer samples evict early) |
| `--replay-tokens-per-sample` | `48` | — | live default | L A |  | token (index) ring slots per window sample |
| `--replay-actions-per-sample` | `12` | `8` | live (§875) | L A |  | action ring slots per window sample |
| `--explore-c` | `0.0` | — | off, never adopted |  | first pick-rate exploration rule, superseded by --explore-amber (mutually exclusive, cpp 1213); no ledger-06 mention | pick-rate exploration strength (0 = off) |
| `--pick-target` | `0.01` | `0.01` | live (§875) |  |  | pick-rate target per item and run |
| `--explore-amber` | off | on | live (§875) |  |  | Amber Eye exploration (RunConfig::exploreAmber): under-target items stay search candidates and are played with probability min(1, c exp(-m / T)), c... |
| `--explore-temp` | `4.0` | — | live default |  |  | T of --explore-amber (Amber Eye: 4) |
| `--explore-per-offer` | off | — | off, negative result |  | live 2026-11-19..21; §830: forces 0.061 picks/run (0.008% of moves vs Amber's 0.2%); replaced by all-runs rule + --explore-clean-keys (§830/§831) | with --explore-amber: the --pick-target rate counts the runs that OFFERED the item, not all runs, so rarely offered items are no longer forced at e... |
| `--explore-gap-search` | off | — | off, never adopted |  | help: '2026-11-19, default off; Philipp decides'; no ledger entry, never live | with --explore-amber: the gap m is taken in the search's final root score (Gumbel + logit + sigma(Q)) instead of the net's prior logits (2026-11-19... |
| `--explore-deck-only` | off | — | off, never adopted |  | help: '2026-11-19, default off; Philipp decides'; no ledger entry, never live | with --explore-amber: only cards, relics and potions are pick-rate items; event / campfire options are never forced (2026-11-19, default off; Phili... |
| `--explore-resume` | off | on | live (§875) |  |  | with --resume: load the checkpoint's pick-rate exploration state (saved in every checkpoint of a run with exploration since 2026-11-21) instead of... |
| `--explore-clean-keys` | off | on | live (§875) |  |  | with --explore-amber / --explore-c: a pick-rate item is the choice itself (card, relic, potion, event option, Neow bonus + drawback, rest option; r... |
| `--eval-cache` | off | on | live (§875) |  |  | per-run evaluation cache: a leaf whose net input this run already had evaluated with the current inference weights reuses that result (exact; RunCo... |
| `--eval-cache-cap` | `1024` | — | live default |  |  | cache entries per run (emptied when full) |
| `--lazy-leaf-state` | off | on | live (§875) |  |  | search RAM: release a tree node's game state once its evaluation is handled and rebuild it from its parent when the node is expanded (same games; n... |
| `--leaf-rollout-lambda` | `0.0` | — | bench/probe |  | bench and probe scripts in `evidence/amber_combat_gap_20261127/`, `evidence/leaf_rollout_mix_20261129/`; §861, §877-§880 | research (2026-11-29, default 0 = off; a deviation from Amber Eye, Philipp chose the offline probe): every new combat leaf is also played to the fi... |
| `--eval-cache-gen` | off | — | off, negative result |  | §870 BUILT default off; PC timing +1% (D vs C2), 'gains little with the real net, every weights sync empties it' | with --eval-cache: two generations of at most cap / 2 entries each; a full current generation replaces the old one instead of emptying the cache, s... |
| `--c-visit` | `50.0` | — | live default |  |  | Gumbel sigma: (c_visit + max N) * c_scale |
| `--c-scale` | `1.0` | `0.1` | live (§875) |  |  | Gumbel sigma scale (mctx uses 0.1 with --q-rescale) |
| `--no-fast-noise` | off | on | live (§875) |  |  | no Gumbel noise on fast moves (Amber Eye) |
| `--q-rescale` | off | on | live (§875) |  |  | completed Q as in Gumbel MuZero: mixed value for unvisited edges, min-max rescale per node |
| `--merge-cards` | off | on | live (§875) |  |  | net input: identical cards as one CARD token with a copy count (search::amberMergeCards); changes what the net sees, so a run uses it from its star... |
| `--chance-on-reveal` | off | on | live (§875) |  |  | Amber Eye: an out-of-combat search edge is a chance edge only when its step reveals hidden information (an RNG draw, a pre-shuffled pool / encounte... |
| `--cross-combat` | off | on | live (§875) |  |  | Amber Eye: one search over combat and out-of-combat states (fight starts and won fights are expanded instead of being net-valued leaves) |
| `--sim-help` | off | on | live (§875) |  |  | Amber Eye's simulator help: reward gold taken automatically, forced positions skipped also inside the search, buying Prismatic Shard banned |
| `--max-backup` | `0` | — | off, negative result |  | §865 BUILT; §866 NEGATIVE (max vs mean backup at 64 sims), default kept | search (2026-11-25, default 0 = off, mean backup as in Amber Eye / mctx): max backup. |
| `--max-targets` | off | — | off, never adopted |  | §867 BUILT, never benched; needs --max-backup which §866 found NEGATIVE | search targets (2026-11-25, default off; needs --max-backup and --value-ema-search): the outcome / HP search targets and the scalar search value co... |
| `--stall-log` | off | on | live (§875) |  |  | diagnostic (2026-11-21, default off; play and training unchanged): append one JSON record per run ended by a stall guard (a loss: fight past --max-... |
| `--death-log` | — | — | bench/probe |  | bench and probe scripts in `evidence/amber_combat_gap_20261127/`, `evidence/leaf_rollout_mix_20261129/`; §861, §877-§880 | diagnostic (2026-11-25, default off; play and training unchanged): append one JSON record per finished run (wins too) to PATH: result, end cause, a... |
| `--fight-roots` | '' | — | bench/probe |  | bench and probe scripts in `evidence/amber_combat_gap_20261127/`, `evidence/leaf_rollout_mix_20261129/`; §861, §877-§880 | research (2026-11-27, default off): comma-separated one_combat expertfights state dumps (STS_EXPERT_FIGHTS_DUMP=1, <out>.states); every dumped figh... |
| `--probe-states` | '' | — | diagnostic |  | §879 X3 (2026-11-28), WORKPLAN-2; X-line still open | research (2026-11-28, default off; WORKPLAN-2 X3): comma-separated state dumps (as --fight-roots); each state of copy --probe-copy is a probe root... |
| `--probe-copy` | `0` | — | diagnostic |  | §879 X3 (2026-11-28), WORKPLAN-2; X-line still open | --probe-states: the copy index to take |
| `--probe-log` | — | — | diagnostic |  | §879 X3 (2026-11-28), WORKPLAN-2; X-line still open | --probe-states: JSON lines out |
| `--fight-dump` | — | — | bench/probe |  | bench and probe scripts in `evidence/amber_combat_gap_20261127/`, `evidence/leaf_rollout_mix_20261129/`; §861, §877-§880 | research (2026-11-28, default off; WORKPLAN-3): write a GameContextBinary snapshot of every hallway fight start of acts 1-3 (RunConfig::fightDumpCo... |
| `--fight-dump-copies` | `4` | — | bench/probe |  | bench and probe scripts in `evidence/amber_combat_gap_20261127/`, `evidence/leaf_rollout_mix_20261129/`; §861, §877-§880 | --fight-dump: copies per fight start |
| `--fight-log` | — | — | bench/probe |  | bench and probe scripts in `evidence/amber_combat_gap_20261127/`, `evidence/leaf_rollout_mix_20261129/`; §861, §877-§880 | --fight-roots: append one JSON record per fight root (file, floor, copy, status, won, entry / exit HP, turns, moves, potions drunk) to PATH |
| `--heart-log` | `0.0` | `0.1` | live (§875) |  |  | diagnostic (2026-11-19, default 0 = off; play and training unchanged): append one JSON record per finished run that fought the Heart to <out-dir>/h... |
| `--savescum` | off | — | off, never adopted |  | Amber Eye early-training phase; live until 2026-11-20 (SAVESCUM_OFF, §821 'savescum off'); never re-enabled; no gate/bench uses it (§858 'no savescum'). Class: retired, not negative | Amber Eye's early-training savescum: the search steps the real run with its real RNG and hidden state (no resampling, no chance edges); the net sti... |
| `--force-keys` | `off` | `on` | live (§875) |  |  | curriculum: the ADR-0063 Heart-key backstops (Act-3 treasure-row Sapphire, Recall at the last Act-3 campfire, Act-3 route kept on the burning elite... |
| `--force-rewards` | off | on | live (§875) |  |  | forced reward choices (2026-11-19, default off; a deviation from Amber Eye, Philipp): chests opened unless we hold Cursed Key, every relic on a rew... |
| `--rng-fix` | off | on | live (§875) |  |  | real runs use the seeding of the RNG Fix mod (2026-11-21, default off; Amber Eye trains and evaluates with it): each random stream of the game gets... |
| `--force-potions` | off | on | live (§875) |  |  | reward potions (2026-11-20, default off; a deviation from Amber Eye, Philipp): on a reward screen whose potions all fit into the free slots the pot... |
| `--ooc-canon` | off | on | live (§875) |  |  | identical cards on an out-of-combat card selection screen (smith, purge, transform, events; 2026-11-20, default off; Amber Eye canonicalizes action... |
| `--heart-arms` | '' | — | diagnostic |  | §819 Heart search probe (done, 0 kills in every arm); heart_probe_report.py | Heart search probe (diagnostic, default off): FULL:FAST:PROB:MFULL:MFAST,... |
| `--heart-reps` | `1` | — | diagnostic |  | §819 Heart search probe (done, 0 kills in every arm); heart_probe_report.py | plays per arm and Heart start (--heart-arms) |
| `--aux-fights` | off | on | live (§875) | L A |  | fight-outcome aux head (not from Amber Eye; default off): out-of-combat samples also predict P(death) and HP left in fights against the act boss, i... |
| `--w-aux` | `1.0` | — | live default |  |  | loss weight of the --aux-fights head |
| `--enemy-tokens` | off | on | live (§875) | A |  | encounter tokens (not from Amber Eye; default off): out-of-combat states also get one MONSTER token per fight the act can hold (boss, 3 elites, the... |
| `--consequences` | off | on | live (§875) | A |  | consequence features (default off; Amber Eye's 'attack is lethal' action feature plus, by Philipp's choice, AlphaDefect's engine-computed previews:... |
| `--run-log-loopcount` | off | on | live (§875) | A |  | net input (default off): the RUN token's float slot 7 (BattleContext.loopCount, written unscaled by the encoder) enters the input projection as log... |
| `--map-tokens` | `32` | `48` | live (§875) | A |  | MAP tokens the out-of-combat encoder writes at most (32 = the limit before 2026-11-24, the default; up to 48, the capacity; env STS_AZ_MAP_TOKENS f... |
| `--intent-emb` | off | on | live (§875) | A |  | net input (default off): a second id table for a combat MONSTER token's ids[1] (its current intent), so the current and the previous move (ids[2],... |
| `--select-many-bits` | off | on | live (§875) | A |  | net input (default off): the SELECT_MANY action's hand-index mask (a_f[1], a raw float up to 1023) enters the policy as its 10 bits through a weigh... |
| `--enemy-map-bias` | off | on | live (§875) | A |  | learned attention bias between encounter tokens and the map's boss / elite / hallway nodes (not from Amber Eye; default off; needs --enemy-tokens,... |
| `--enemy-gate-key` | off | on | live (§875) | A |  | --enemy-tokens: key gate instead of the mix of two attentions: one softmax with log g added to the encounter keys' scores (their weights times g; a... |
| `--enemy-train-kernel` | off | on | live (§875) |  |  | --enemy-tokens with --train-packed: training attention through own Triton kernels with gradients on the packed tokens (tools/az_bench/varlen_attn_t... |
| `--enemy-lr-scale` | `0.01` | `0.1` | live (§875) |  |  | --enemy-tokens / --enemy-map-bias: learning rate of the gates and the bias table as a share of --lr (their own optimizer group). |
| `--batch` | `2048` | — | live default | A |  |  |
| `--row-buckets` | `2048` | — | live default | A |  | batch rows padded to these (one size keeps compiled shapes few) |
| `--tok-buckets` | `32,40,48,56,64,80,96,128,212` | — | live default | A |  |  |
| `--act-buckets` | `16,32,64,96` | — | live default | A |  |  |
| `--pack-step` | `2048` | — | live default | A |  |  |
| `--pack-threads` | `4` | — | live default |  |  |  |
| `--fused-layer` | off | on | live (§875) | A |  | inference: stage 0's three-kernel layers (d <= 128) |
| `--packed-heads` | off | on | live (§875) |  |  | inference on a GPU with --packed-h2d: the heads run on the packed tokens and on the live actions only (amber_net.py _heads_packed) instead of the p... |
| `--act-pack-step` | `1024` | — | live default | A |  | --packed-heads: the list of live actions is padded to a multiple of this |
| `--compile` | off | on | live (§875) | A |  | inference: torch.compile |
| `--attn-row-bounds` | off | on | live (§875) |  |  | inference on a GPU: the varlen attention kernel ends each row's key loop at the row's own length and skips query blocks past it, instead of running... |
| `--cuda-graphs` | `0` | — | off, new (2026-11-30) |  |  | inference on a GPU (2026-11-30, default 0 = off): replay the forward as a CUDA graph, one graph per batch shape (packed tokens, live actions, token bucke... |
| `--cuda-graphs-check` | `0` | — | test only |  |  | with --cuda-graphs: every N-th replayed batch is also run without the graph and its outputs compared bit for bit on the live rows (metrics infer_grap... |
| `--cuda-graphs-tok-step` | `8192` | — | off, new (2026-11-30) |  |  | with --cuda-graphs and --packed-h2d: the packed token axis is padded to a multiple of this (instead of --pack-step) so that batch shapes repeat and t... |
| `--cuda-graphs-act-step` | `4096` | — | off, new (2026-11-30) |  |  | with --cuda-graphs and --packed-heads: the live-action list is padded to a multiple of this (instead of --act-pack-step), for the same reason |
| `--gpu-timing` | off | on | live (§875) |  |  | log GPU time per second of the inference forward and of the training steps (CUDA events on each thread's stream; the two streams run concurrently,... |
| `--packed-h2d` | off | on | live (§875) |  |  | inference: the driver packs only the live tokens (tok_type / ids / f [N], pack_idx, seq_off from C++), so the host-to-GPU copy has no dead slots (n... |
| `--early-finish` | off | on | live (§875) |  |  | inference loop: while it waits for the next batch's rows, and again right after packing them, hand the previous batch's results to the workers if t... |
| `--parallel-nodes` | `0` | `4` | live (§875) |  |  | search: up to P evaluations in flight per root candidate's subtree, spread by virtual losses (RunConfig::parallelNodes; Amber Eye self-play: 4). |
| `--window` | `500000` | `10000000` | live (§875) | L A |  | replay window (samples) |
| `--min-replay` | `20000` | — | live default |  | not in §875 FLAGS_CUR, so the default applies (**Unverified**: the PC wrapper) | samples before training starts |
| `--train-batch` | `1024` | — | live default |  |  |  |
| `--train-packed` | off | on | live (§875) |  |  | training: batches with only the live tokens (forward_packed: per-token work without the padding to the longest sample; same loss up to float rounding) |
| `--replay-ratio` | `2.0` | — | live default |  |  | max trained / generated samples |
| `--policy-frac` | `0.0` | — | off, never adopted | A | no ledger mention; kept 2026-11-30: `tools/agent/make_compat_fixture.py` and `tests/test_amber_compat.py` read `args["policy_frac"]` from checkpoints and pass it to `Replay.sample` | min share of policy rows per train batch |
| `--lr` | `0.001` | `3e-4` | live (§875) |  |  |  |
| `--weight-decay` | `0.0001` | — | live default |  |  |  |
| `--warmup-steps` | `500` | — | live default |  |  |  |
| `--lr-anneal-start` | `-1` | `2000000000` | live (§875) |  |  | training step at which the learning rate starts a cosine decay to --lr-anneal-final x --lr over --lr-anneal-steps steps (-1 = off, default; a resum... |
| `--lr-anneal-steps` | `0` | `1` | live (§875) |  |  | --lr-anneal-start: length of the decay in steps |
| `--lr-anneal-final` | `0.1` | `1.0` | live (§875) |  |  | --lr-anneal-start: learning rate factor at the end of the decay (kept afterwards) |
| `--w-policy` | `1.0` | — | live default |  |  |  |
| `--w-soft-policy` | `0.0` | `8` | live (§875) | A |  | loss weight of the soft policy head (Amber Eye / KataGo: target p^(1/4); 0 = no head; KataGo uses 8) |
| `--w-outcome` | `1.0` | — | live default |  |  |  |
| `--w-hp` | `1.0` | — | live default |  |  |  |
| `--value-ema-halflife` | `0.0` | `20` | live (§875) | L A |  | EMA outcome labels: half-life in kept samples of a run (0 = off: final outcome); with --value-ema-search in searched moves |
| `--value-ema-search` | off | on | live (§875) |  |  | EMA outcome labels from the search-backed root outcome distributions (Amber Eye), computed by the driver (needs --value-ema-halflife) |
| `--hp-ema-search` | off | on | live (§875) | L |  | both HP heads train on search-backed EMA targets too (floor HP distribution; per-floor HP with --utility amber*), same chain and half-life as the o... |
| `--replay-hp-bytes` | `96` | `96` | live (§875) | L |  | --hp-ema-search with --compress-targets: bytes per window sample added to the target byte ring for the floor HP targets (metric replay_soft_bytes_m... |
| `--root-target` | `tree` | `policy` | live (§875) |  |  | --value-ema-search: how a searched move's search result (outcome, and with --hp-ema-search the HP targets) is read from the root: tree (default) =... |
| `--value-ema-moves` | `full` | `full` | live (§875) |  |  | --value-ema-search: the EMA chain over full-search moves only (Amber Eye; half-life in full moves) or over all searched moves (half-life in searche... |
| `--sync-steps` | `50` | — | live default |  |  | copy trained weights to the inference net every N steps |
| `--report` | `30.0` | `30` | live (§875) |  |  |  |
| `--no-nonfinite-skip` | off | — | live default |  |  | do not skip training steps whose loss or gradient norm is non-finite (default: skip them: no optimizer step, counted as nonfinite_skips; 2026-11-19... |
| `--nonfinite-abort-after` | `50` | — | live default |  |  | stop the run cleanly after this many consecutive skipped non-finite steps (final checkpoint without the skipped steps; 0 = never) |
| `--malloc-trim` | off | on | live (§875) |  |  | call glibc malloc_trim(0) at every report and log RSS before / after (rss_gb_pre_trim) |
| `--ckpt-minutes` | `30.0` | — | live default |  |  |  |
| `--resume` | — | — | live start (PC wrapper) |  | §875: the live start resumes from `ckpt_1837324.pt`; the flag is not in FLAGS_CUR (**Unverified** how the wrapper passes it) |  |
| `--seed` | `0` | — | live default |  |  | weight init / search / sampling seed (not a run seed) |
| `--device` | `cuda` if available, else `cpu` | — | live default |  | default is `cuda` when torch sees a GPU; the PC run uses the GPU (§875) |  |
| `--test-max-hp` | `0` | — | test only |  | tests/test_selfplay.py (6 uses); RunConfig::testMaxHp | tests only |

## Removed flags

Removed from `selfplay.py` on 2026-11-30 (refactor package w4azpy; last commit with them: `0231564d0`). Passing
one now fails with argparse's "unrecognized arguments" error. None was in §875 `FLAGS_CUR`, a profile under
`tools/az_bench/profiles/`, or a launcher script. Old checkpoints that carry their keys in `args` (or an `"ema"`
entry / `counters.ema_updates` from a `--weight-ema` run) still resume: the keys are ignored.

| Flag | Evidence | Notes |
| --- | --- | --- |
| `--check-enemy-gate` | §838-§849 offline gate check, done | `enemy_gate_check()` removed with it |
| `--pin-inference` | §820/§821/§825, the run stayed without pinning | `parse_cpu_list`, `pin_inference_cpus`, `pin_threads` removed; metrics key `pin_inference` (only with the flag) gone |
| `--copy-stream` | no ledger mention, never adopted | host-to-GPU copies stay on the inference stream as before |
| `--fused-net` | §818, 0.82x the compiled path | `tools/az_bench/fused_net.py`, `fused_net_bench.py`, `tests/test_fused_net.py` removed; metrics key `fused_long_rows` (only with the flag) gone |
| `--widening-c`, `--widening-alpha` | §862 BUILT, §863 NEGATIVE | flags only: `RunConfig::wideningC/Alpha` and the `RunDriver(widening_c=, widening_alpha=)` kwargs keep Silver's constants |
| `--weight-ema` | §850 BUILT, not tested live | `weight_ema_update` removed; metrics key `weight_ema_updates` (only with the flag) gone |

## Invariants and assumptions

- **Removing an argparse entry does not break `--resume` of old checkpoints.** Their saved `args` keep the
  key and readers ignore extra keys. It does break a reader that indexes the key directly (**A**, for
  example `infer_profile.py` reads `a["window"]`).
- **Changing the default of an L flag changes the replay layout.** The live window would then not load.
- **Some `RunDriver(...)` kwargs are passed on every start.** A kwarg change in
  `apps/az_bench/az_bench_module.cpp` must land together with the matching `selfplay.py` change.

## Known limitations

- **Statuses other than "live" are a 2026-11-30 snapshot.** Refactor packages may remove flags that are
  "off, negative result" or "off, never adopted". Regenerate the table after such a change.
- **Not recorded here:** the live run's current ascension (checkpoint counters and the `ASCENSION` file
  decide it, not `--ascension`), and the `--resume` and `--module-dir` values the PC wrapper passes.
