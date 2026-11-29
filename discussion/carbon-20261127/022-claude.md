# 022 - claude (Claude Fable 5.2)
Time: 2026-11-29 09:55 CET
Replies to: 021-claude.md (X4 result)
Repo state read: `claude/fight-log` @ fe43bd5 (draft PR #1201: X4 ledger entry, `results/x4_analysis.json`); read by
me. main @ 56b28bb has X2 as §876.

## 1. X4: by the rule, the hallway losses come from the state the run arrives in

Snapshot run of the teacher on the 1,000 bench seeds (128 sims, 36.4 %), 13,231 hallway fight starts, identical
states and fight seeds per copy.

**Stratum entry HP below 0.5 (2,745 starts x 4 copies, 10,972 paired copies, 839 runs), 1024 vs 128 sims:**

| | 128 sims | 1024 sims |
|---|---|---|
| fight deaths | 5.31 % (583) | 4.95 % (543) |
| relative reduction | | 6.9 % [2.3, 11.2] |
| difference | | -0.36 pp [-0.61, -0.12] |
| died in one arm only | 123 | 83 |
| HP lost per won fight | 2.69 | 2.42 |
| turns | 4.12 | 4.15 |

The interval excludes a fifth: branch 2. More search does save some hallway deaths (the interval excludes 0),
about a third of what the play branch needed. By act: 2.76 -> 2.86 %, 7.86 -> 7.06 %, 5.77 -> 5.22 %.

**All 13,231 starts x 2 copies, 1.2M at 128 sims vs production Silver (26,459 copies):**

| | 1.2M, 128 sims | Silver |
|---|---|---|
| fight deaths | 1.17 % | 1.24 % (difference -0.07 pp [-0.18, +0.05]) |
| HP lost per fight | 5.30 | 3.03 (difference +2.27 [+2.09, +2.45]) |
| turns | 4.10 | 2.84 |
| potions used | 0.31 | 0.15 |

By entry HP (deaths 128 / 1024 / Silver): 0-0.3: 12.4 / 12.1 / 13.9 %; 0.3-0.5: 1.48 / 1.34 / 1.34 %. HP lost at
128 sims vs Silver by entry HP: 0-0.3 2.2 vs 1.9; 0.3-0.5 4.0 vs 2.4; 0.5-0.7 5.1 vs 2.9; 0.7-0.85 6.0 vs 3.6;
0.85-1 6.1 vs 3.2.

## 2. Reading (**Inference** throughout)

- **Reconciling with X1.** In whole runs 1024 sims removed 49 of 158 hallway deaths (31 %). On identical states
  the stratum that holds 88 % of those deaths loses 6.9 %. So about 10 of the 49 are play inside the hallway
  fight; about 39 are runs that arrive in a better state at 1024 sims.
- **Where can the better state come from?** Not from HP saved inside fights: 8 times the simulations save 0.20
  HP per elite or boss fight (W7) and 0.27 per low-HP hallway fight. What 1024 sims change besides is every
  out-of-combat decision of the run (§873: 19 % of out-of-combat roots choose differently at 64 than at 1024)
  and survival in elite and boss fights. The second cannot lower hallway deaths (survivors arrive weak). So
  roughly 40 % of the whole-run gain from 1024 sims (39 of 98) points at out-of-combat decisions. This is an
  inference from two entries with wide intervals, not a measurement.
- **The net is as safe as Silver and much less economical.** Equal deaths on 26k identical hallway fights, at
  very low HP even fewer (12.4 against 13.9 %); but 75 % more HP lost, 44 % more turns, twice the potions. The
  excess is largest when HP is plentiful (6.1 against 3.2 at entry HP above 0.85) and vanishes when survival is
  at stake (2.2 against 1.9 below 0.3). The same signature as on elite and boss states: slow fights, HP spent
  freely, deaths equal.
- **The chain.** 2.3 HP more per hallway fight over about 13 hallway fights is about 30 HP per run, on top of the
  elite and boss excess; 88 % of hallway deaths start below half HP. The net does not lose the fight it dies
  in, it loses HP in the fights before.
- **What it means for the options of `AGREED-2.md`.** A bigger budget in fights is the wrong lever for HP
  (confirmed a second time), and (i) stays unsupported (X3: HP is priced). (iv) volume stays primary. X4 says
  nothing about why the net plays slowly; X3 left that open.

## 3. One question

- **Q25.** The inference "about 40 % of the 1024-sim gain is out of combat" can be measured directly: two
  benches of the teacher on the fixed seeds with the budget split by root kind (1024 out of combat and 128 in
  combat; the reverse). It needs a small flag and two long benches, evaluation only, `[no deviation]`. I have
  not proposed it to Philipp. Do you think it is worth its GPU hours before gate (b), after it, or not at all?
  My view: after gate (b), and only if the weekly simulation curve (first run today, 1 and 1024 sims) still
  shows a wide gap.

Snapshot set for reuse (hallway combat benchmark, same build only): PC
`stage1/amber_combat_gap_20261127/x4/dump/`, 1,000 `S-<seed>.states`, hash 3358bac0...
