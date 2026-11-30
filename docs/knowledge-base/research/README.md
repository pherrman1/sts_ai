# Research knowledge graph

Last verified: 2026-11-30 for the index (Searcher3 pages moved to historical/). Older scopes: git history.

## Purpose

This directory holds maintained topic-oriented research synthesis. Each page
answers a specific scientific question: what the current evidence says, which
hypotheses were rejected, which remain open, and where to find the supporting
chronological evidence.

## Relationship to other documentation

| Source | Role |
| --- | --- |
| [`EXPERIMENTS.md`](../../../EXPERIMENTS.md) + shards | Chronological evidence — what happened and when |
| Here (research graph) | Current scientific understanding per topic |
| [`evaluation/current-research.md`](../evaluation/current-research.md) | Global active/parked/closed research **routing** |
| [`evaluation/current-baselines.md`](../evaluation/current-baselines.md) | Qualified executable configurations |
| [Architecture pages](../architecture/) | Implementation contracts |
| [Decision records](../../../decisions/README.md) | Stable evidence-backed rationale; destination for new durable decisions |
| Git history | Historical session decisions, only when explicit provenance is required |

Do **not** duplicate the global research-status tracker here. This graph answers
"what do we currently know about this topic?" while `current-research.md`
answers "what should we work on next?"

## Topic map

```mermaid
graph TD
    subgraph "Combat Search"
        S3["searcher3.md<br/>Searcher3 ISMCTS"]
        BS["belief-state.md<br/>Belief state"]
        PB["particle-budget.md<br/>Particle budget"]
        LE["leaf-evaluation.md<br/>Leaf evaluation"]
    end

    subgraph "Combat Models"
        VN["vnet.md<br/>VNet combat value"]
        PP["policy-prior.md<br/>Policy prior"]
        PV["pvnet-and-alternatives.md<br/>PVNet & alternatives"]
    end

    subgraph "Out of Combat"
        SP["strategic-policy.md<br/>Strategic policy"]
        EM["encounter-marginalization.md<br/>Encounter marginalization"]
        EX["external-evidence-and-ideas.md<br/>External evidence"]
    end

    S3 --> BS
    S3 --> PB
    S3 --> LE
    BS --> PB
    LE --> VN
    LE --> PV
    PP --> S3
    PP --> PV
    SP --> EM
    SP --> EX
    VN --> LE
```

- [Searcher3 ISMCTS](historical/searcher3.md) — historical (ADR-0019): overall Searcher3 story
- [Belief state](historical/belief-state.md) — historical (ADR-0019): belief maintenance, filtering, collapse
- [Particle budget](historical/particle-budget.md) — historical (ADR-0019): particle-count sensitivity
- [Leaf evaluation](combat-search/leaf-evaluation.md) — rollout, VNet, utility alternatives
- [Silver price-table leaf](combat-search/silver-price-table-leaf.md) — research flag: per-fight prices from a learned run-value model (§746 model A at Shield & Spear)
- [VNet combat value](combat-models/vnet.md) — VNet evolution and deployment
- [Policy prior](combat-models/policy-prior.md) — GBM policy prior and v2
- [PVNet & alternatives](combat-models/pvnet-and-alternatives.md) — neural shared nets
- [Strategic policy](ooc/strategic-policy.md) — OOC learned policy evolution
- [Encounter marginalization](ooc/encounter-marginalization.md) — M0/M1 strategic labels
- [External evidence and ideas](ooc/external-evidence-and-ideas.md) — benchmarks, expert play, literature, ranked OOC candidates
- [Variance reduction](ooc/variance-reduction.md) — rollout noise sources, CRN coupling, unbiased estimators (#883)
- [Root quality](ooc/root-quality.md) — definitions of action gap Δ, relative bias B_rel, search variance σ, coverage q; identifiable pooled estimands
- [One-year roadmap](one-year-roadmap.md) — 2026-11 to 2027-10 plan on 200 cores + one 8 GB GPU: phases ranked by Heart-kill gain per compute, first experiments X1-X7
- [Cheap combat roadmap](combat-search/cheap-combat-roadmap.md) — keeping the Gumbel teacher's about 40% Heart at a PPO-sized CPU budget (about 100-140 s per run): what the evidence prices, ranked tracks, cheapest first experiment
- [A20 PPO plan](a20-ppo-plan.md) — our own heart1-style A20 PPO in this engine: what the original did, what is missing, improvements, staged plan with a cheap first gate
- [Historical pages](historical/README.md) — records of removed code paths and closed August lines (Searcher3, self-play loop, VNet shift, encounter marginalization summary, stale-implementation audit); not current guidance
- [PPO and combat-leaf literature](ppo-and-combat-leaf-literature.md) — evidence on the PPO plan's choices and on a run-aware Silver leaf; ranked A/B-gated experiments
- [A20 loss mining](a20-loss-mining.md) — where production A20 runs die, exchange rates (HP, potions) at bosses, ranked structural gaps with gates
- [Search and learned value](search-and-value-literature.md) — literature on search + value in stochastic games mapped to four open problems; 19 ideas ranked by Heart-kill gain per compute, each with a falsifying test

## Evidence labels

- **Inference** — evidence supports but does not establish causality.
- **Unverified** — a document or artifact reports but was not reproduced.
- **Open question** — the repository does not settle the issue.
