#!/usr/bin/env bash
# Rollout leaf mix probe (PREREG.md): plays the X4 hallway dump with each arm, in chunks of 100 state files, so an arm
# stopped by the RAM guard or a bench resumes at its first unfinished chunk. Needs Philipp's typed go before launch.
# usage: run_arms.sh MODULE_DIR [ARM ...]   (arms: L0 L50 L25 L100 C256; default all, in that order)
set -u
MOD=$1; shift
ARMS=${*:-"L0 L50 L25 L100 C256"}
S=~/Documents/sts/stage1; G=$S/amber_combat_gap_20261127; X=$G/x4
O=$S/leaf_rollout_mix_20261129; LOG=$O/chain.log; mkdir -p $O
R=${REPO:-~/Documents/sts/leafmix_repo}; CK=$S/amber_scratch/ckpt_1828683.pt
F0=$(cat $G/smoke/flags_common.txt)
GPU="--packed-h2d --fused-layer --gpu-timing"
log() { echo "$(date '+%F %T') $*" >> $LOG; }
# a periodic bench (X4's detection: a frozen-net selfplay that is not ours)
other() { pgrep -f 'selfplay.py.*--min-replay' | while read p; do grep -q leaf_rollout_mix /proc/$p/cmdline 2>/dev/null || echo $p; done | head -1; }
guard() {   # stop $1 if MemAvailable < 1000 MB or a periodic bench starts
  while kill -0 $1 2>/dev/null; do
    A=$(awk '/MemAvailable/{print int($2/1024)}' /proc/meminfo)
    if [ "$A" -lt 1000 ]; then log "guard: MemAvailable=$A, stop $1"; kill $1; fi
    if [ -n "$(other)" ]; then log "guard: bench started, stop $1"; kill $1; fi
    [ -e $O/STOP ] && { log "guard: STOP file, stop $1"; kill $1; }
    sleep 5
  done
}
ls $X/dump/*.states | sort > $O/all_states.txt
split -l 100 -d -a 3 $O/all_states.txt $O/chunk.
[ -f $O/provenance.txt ] || { (cd $R && echo "code $(git rev-parse HEAD)"; sha256sum $CK; cat $X/dump.sha256; echo "flags $F0") > $O/provenance.txt; }
cd $R
for arm in $ARMS; do
  case $arm in
    L0) L=0; SIMS=128;; L25) L=0.25; SIMS=128;; L50) L=0.5; SIMS=128;; L100) L=1.0; SIMS=128;; C256) L=0; SIMS=256;;
    *) log "unknown arm $arm"; exit 2;;
  esac
  F=$(echo "$F0" | sed "s/--fast-sims 128/--fast-sims $SIMS/")
  EXTRA=""; [ "$L" != 0 ] && EXTRA="--leaf-rollout-lambda $L"
  for c in $O/chunk.*; do
    k=$(basename $c); out=$O/$arm/$k
    [ -e $out/DONE ] && continue
    while [ -n "$(other)" ] || [ -e $O/HOLD ]; do sleep 60; done
    rm -rf $out; mkdir -p $out
    nice -n 10 tools/seed_guard.sh python3 tools/az_bench/selfplay.py --module-dir $MOD --device cuda --out-dir $out \
      --init-net $CK --ascension 20 $F $GPU $EXTRA --seed-base 160300000 --max-runs 1000000 --workers 3 --games 40 \
      --fight-roots "$(paste -sd, $c)" --fight-log $out/fights.jsonl > $out/out.log 2>&1 &
    p=$!; guard $p; wait $p; rc=$?
    log "$arm $k rc=$rc copies=$(wc -l < $out/fights.jsonl 2>/dev/null || echo 0)"
    [ $rc = 0 ] && touch $out/DONE
    BOOT_REPS=2000 python3 -I $R/docs/experiments/evidence/leaf_rollout_mix_20261129/analyze.py $O $O/summary.json > /dev/null 2>&1   # live dashboard
    [ -e $O/STOP ] && { log "STOP"; exit 0; }
  done
  log "$arm done"
done
python3 -I $R/docs/experiments/evidence/leaf_rollout_mix_20261129/analyze.py $O $O/result.json > /dev/null 2>&1
log CHAIN_DONE
