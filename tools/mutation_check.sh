#!/usr/bin/env bash
# Mutation testing: deliberately break the bootloader in ways that matter and
# check that the test suite notices. A test suite that still passes when the
# CRC check is removed is not testing power-failure safety, however green it is.
#
# Each mutant is applied to a scratch copy of the repository, never in place.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

mutants=(
  "core/src/journal.c|get32(\&b\[28\]) != ib_crc32(b, 28)|0|journal ignores CRC (torn records accepted)"
  "core/src/journal.c|r.seq > best->seq|r.seq < best->seq|journal picks the OLDEST record"
  "core/src/boot.c|err = set_state(\&j, IB_ST_BACKUP|err = set_state(\&j, IB_ST_INSTALL|update skips the backup copy"
  "core/src/boot.c|if (cur.attempts >= c->max_trial_boots)|if (0)|trial image is never reverted"
  "core/src/image.c|if (h.security_counter < min_counter)|if (0)|anti-rollback check removed"
  "core/src/image.c|if (!ct_equal(digest, h.payload_hash, sizeof(digest)))|if (0)|payload hash not compared"
)

survivors=0
for m in "${mutants[@]}"; do
  IFS='|' read -r file from to desc <<<"$m"
  rm -rf "$WORK/src" && cp -r "$ROOT" "$WORK/src" && rm -rf "$WORK/src/build"*
  sed -i "s|$from|$to|" "$WORK/src/$file"
  if cmp -s "$ROOT/$file" "$WORK/src/$file"; then
    echo "ERROR: mutant '$desc' did not apply"; exit 2
  fi
  cmake -S "$WORK/src/host" -B "$WORK/build" -DCMAKE_BUILD_TYPE=Release -DIB_WERROR=OFF >/dev/null
  if ! cmake --build "$WORK/build" -j >/dev/null 2>&1; then
    echo "killed (compile)  : $desc"; continue
  fi
  if ctest --test-dir "$WORK/build" >/dev/null 2>&1; then
    echo "SURVIVED          : $desc"; survivors=$((survivors + 1))
  else
    echo "killed            : $desc"
  fi
  rm -rf "$WORK/build"
done
echo "$survivors mutant(s) survived"
exit $(( survivors > 0 ))
