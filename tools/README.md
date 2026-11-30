# Research tooling

Last verified: 2026-09-08.

## Invocation

All scripts are designed to be run from the repository root:

```bash
cd <repo-root>
python tools/<category>/<script>.py ...
bash tools/<category>/<script>.sh ...
./tools/<category>/<script>.sh ...
```

Shell scripts that previously resided at root have had their internal `cd`
adjusted to preserve repo-root CWD after the move.

## Categories

| Directory | Purpose |
|-----------|---------|
| `analysis/` | Offline analysis, calibration checks, diagnostic probes |
| `data/` | Data preprocessing, tree truncation, format conversion |
| `run/` | Experiment orchestration shell scripts (ablation sweeps, gates, data generation loops) |
| `verify/` | Regression self-tests, deterministic-replay checks, parity validation |

Seed commands use `tools/seed_guard.sh` for positive-count validation, without
an execution-host requirement or general numerical ceiling. Larger local runs
require explicit authorization and frozen provenance, seed ranges/counts,
budgets, and decision rules. See the
[research preflight](../docs/knowledge-base/operations/build-and-debugging.md#decision-bearing-research-run-preflight).

`tools/agent/worktree.py` is the supported linked-worktree lifecycle entry
point. Its read-only `preflight` reports app-managed/external Git metadata
constraints before Git writes. Its `create` and `repair` commands initialize
and verify the pinned `json`/`pybind11` dependencies; `remove` refuses dirty
state and removes the clean checkout without globally deinitializing shared
submodule configuration. Prefer it to raw `git worktree add`/`remove` on
Windows.

`tools/agent/build.py` is the environment-aware entry point for checked-in
Linux CMake presets. It invokes CMake directly when available and otherwise,
on Windows, runs the complete configure/build sequence through one WSL shell.
Requested ccache preset pairs fall back to their ordinary counterpart when the
configured shared cache is unavailable or read-only. The probe runs in the
selected native or WSL build environment and forces configuration when a
fallback changes the binary directory.

`tools/agent/verify_changed.py` runs the verification tier a change needs
(docs, python, or native = the CI gate), chosen from the changed paths; see
`AGENTS.md` "Verification tiers".

`tools/agent/baseline_build.py` exports a baseline ref and its pinned submodule
commits to a temporary source tree, builds one executable, and retains only the
requested artifact under `build/baselines/`; it never creates a linked
worktree.

Existing tools that predate this reorganization (e.g., `tools/analyze_*.py`,
`tools/train_*.py`, `tools/tune_*.py`) remain in the flat `tools/` directory.
They maintain their own conventions and import paths.

Model export scripts have not been moved into a `tools/export/` category.
Root exporters (`export_combat_model.py`, `export_strategic.py`,
`export_strategic_tok.py`, `export_win_model.py`,
`export_ooc_checkpoint.py`) and flat `tools/` exporters
(`tools/export_strategic_predictions.py`; `tools/export_catboost_vnet.py` was removed
2026-11-30, PR #1223, see git history)
retain their existing locations and invocation conventions.

## Active vs reproducibility-only

Scripts under `tools/run/` include both current experiment harnesses (used
in ongoing strategic-policy research) and historical data
generation loops (`datagen_loop.sh`, `datagen2_loop.sh`) retained for
reproducibility. See `docs/knowledge-base/evaluation/current-research.md`
for the active set.

## Intentionally retained root clusters

Several dependency-sensitive clusters remain at repository root because
moving them would require new packaging, `sys.path` manipulation, or broad
import refactors:

- **Strategic token cluster:** `strategic_tok_net.py`,
  `strategic_tok_contract.py`, `strategic_split.py`,
  `strategic_metrics.py`, `strategic_gate_contract.py` — imported by root
  trainers, root exporters, and `tools/` scripts. Moving one would break the
  others.

- **Former self-play scripts:** `train_value_combat.py`, `train_winrate.py`,
  `train_rest_cf.py`, `train_card_cf.py`, `v_server.py`
  and `paired_analysis.py` were driven by the self-play loop, which ADR-0020
  removed. They remain usable standalone.

- **Cross-imported modules:** `train_deckset.py`, `train_combat_deepsets.py`,
  `train_combat_dist.py`, `export_combat_model.py` — imported by both root
  scripts and `tools/` scripts.

- **All remaining root trainers, exporters, and evaluators:** each belongs to
  a research line with its own module and invocation context. Moving them
  individually would require systematic call-site and import auditing across
  the full experiment and self-play infrastructure. This is deferred to a
  later phase.
