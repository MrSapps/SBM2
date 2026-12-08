#!/bin/bash
# tools/publish.sh [BRANCH]  --  push master to origin as a snapshot commit.
#
# Local history still has commits that carry generated ROM translations
# (game_c1a.inc's old GENERATED block, game_c0a.inc's hookgen block), which must
# never leave this machine.  So instead of pushing master's commits, this makes
# one new commit whose tree is master's current tree, on top of origin's branch,
# with the subjects of the local commits since the last publish in its message.
# The local commit last published is remembered in refs/publish/source.
#
# Before pushing it refuses a tree that holds generated code, the ROM, or a
# large file (> 3 MB).
set -euo pipefail
cd "$(dirname "$0")/.."
BR=${1:-master}
git fetch -q origin "$BR"
SRC=$(git rev-parse master)
TREE=$(git rev-parse "master^{tree}")
PARENT=$(git rev-parse "origin/$BR")

if [ "$(git rev-parse "$PARENT^{tree}")" = "$TREE" ]; then echo "publish: origin/$BR already has this tree"; exit 0; fi

bad=0
if git ls-tree -r --name-only "$TREE" | grep -E '\.(sfc|smc)$|_gen\.inc$'; then echo "publish: ROM or generated file in tree" >&2; bad=1; fi
if git grep -l -E 'BEGIN GENERATED|^static void (G_C0|gen_C)[0-9A-F]{4}' "$TREE" -- port 2>/dev/null; then echo "publish: generated code in tree" >&2; bad=1; fi
big=$(git ls-tree -r -l "$TREE" | awk '$4 > 3000000 {print $4, $5}')
if [ -n "$big" ]; then echo "publish: large files: $big" >&2; bad=1; fi
[ $bad = 0 ] || exit 1

LAST=$(git rev-parse -q --verify refs/publish/source || true)
{
  echo "Snapshot of local master $(git rev-parse --short "$SRC")"
  echo
  if [ -n "$LAST" ]; then git log --no-merges --format='- %s' "$LAST..$SRC"; else echo "(first snapshot; generated translations are built from baserom.sfc, not tracked)"; fi
  echo
  echo "Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>"
  echo "Claude-Session: https://claude.ai/code/session_013yYRudknK2ZG55jXm78wyV"
} > "$(git rev-parse --git-dir)/PUBLISH_MSG"
C=$(git commit-tree "$TREE" -p "$PARENT" -F "$(git rev-parse --git-dir)/PUBLISH_MSG")
git push origin "$C:refs/heads/$BR"
git update-ref refs/publish/source "$SRC"
echo "publish: pushed $(git rev-parse --short "$C") (local master $(git rev-parse --short "$SRC")) to origin/$BR"
