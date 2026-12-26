#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 clectric.audio
# Fails when a merge, or a commit that Claude made, is not under the project's own address (CLAUDE.md): GitHub would put
# another one on a merge that is made there. Run it before every push to main. Other people's commits are their own.
cd "$(dirname "$0")/.." || exit 1
git rev-parse -q --verify HEAD >/dev/null 2>&1 || { echo "not a git repository: nothing to look at"; exit 0; }
bad=$({ git log --merges --format='%h %ae %ce'; git log --grep='^Co-Authored-By: Claude' --format='%h %ae %ce'; } |
    grep -v -E ' vellomir@clectric\.audio (vellomir@clectric\.audio|noreply@github\.com)$' | cut -d ' ' -f 1 | sort -u)
[ -z "$bad" ] && echo "every one is under vellomir@clectric.audio" && exit 0
echo "not under vellomir@clectric.audio, do not push:" $bad
exit 1
