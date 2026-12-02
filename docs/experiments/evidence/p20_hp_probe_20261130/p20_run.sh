#!/usr/bin/env bash
# P20 HP-head probe (WORKPLAN-4, Philipp's go 2026-11-30 11:23 CET): 0.44M from scratch on a frozen copy of the
# student's replay ring, arm A --w-hp-floor 1 vs arm B --w-hp-floor 100, identical batches, 20M samples each.
# No game seeds. Settings as the §875 stage-1 distillation (batch 2048, LR 3e-4, 5 % of runs held out, labels only).
# usage: p20_run.sh REPO FROZEN_REPLAY ARCH_CKPT OUT_DIR
set -euo pipefail
REPO=$1; REPLAY=$2; ARCH=$3; OUT=$4
mkdir -p "$OUT"
cd "$REPO"
{
  echo "repo_commit $(git rev-parse HEAD)"
  echo "replay $REPLAY $(du -sb "$REPLAY" | cut -f1) bytes"
  echo "arch_ckpt $ARCH $(sha256sum "$ARCH" | cut -d' ' -f1)"
  echo "start $(date -Is)"
  nvidia-smi --query-gpu=name,memory.total --format=csv,noheader || true
} > "$OUT/provenance.txt"
common=(--replay "$REPLAY" --samples 10000000 --holdout 0.05 --eval-samples 100000 --budget 20000000
        --nets 0.44M --arch-ckpt "$ARCH" --batch 2048 --lr 3e-4 --seed 20261130 --batch-seed 20261131
        --device cuda --eval-every 1000 --grad-share-at 0,0.5,1 --grad-share-batches 16 --per-run-eval
        --min-avail-gb 2.5 --save-nets)
for arm in A:1 B:100; do
  n=${arm%%:*}; w=${arm##*:}
  /usr/bin/time -v python3 tools/az_bench/capacity_probe.py "${common[@]}" --w-hp-floor "$w" \
      --out "$OUT/arm_$n.json" > "$OUT/arm_$n.out" 2> "$OUT/arm_$n.time"
  echo "arm $n done $(date -Is)" >> "$OUT/provenance.txt"
done
python3 docs/experiments/evidence/p20_hp_probe_20261130/analyze.py "$OUT/arm_A.json" "$OUT/arm_B.json" \
    > "$OUT/result.json"
echo "end $(date -Is)" >> "$OUT/provenance.txt"
