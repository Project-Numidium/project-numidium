#!/bin/bash -ex

set -o pipefail

if [[ $# -eq 1 ]]; then
    # Check only changed lines in CI. Keep the full-tree check for local use.
    changes=$(git diff --no-color -U0 "$1" HEAD -- ':(exclude)extern/' '*.cpp' '*.hpp' '*.h' |
        clang-format-diff-14 -p1 -binary clang-format-14 -style file)
    if [[ -n "$changes" ]]; then
        printf '%s\n' "$changes"
        exit 1
    fi
    exit 0
fi

CLANG_FORMAT="${CLANG_FORMAT:-clang-format}"
git ls-files -- ':(exclude)extern/' '*.cpp' '*.hpp' '*.h' |
    xargs -I '{}' -P $(nproc) bash -ec "\"${CLANG_FORMAT:?}\" --dry-run -Werror \"\${0:?}\" &> /dev/null || \"${CLANG_FORMAT:?}\" \"\${0:?}\" | git diff --color=always --no-index \"\${0:?}\" -" '{}' ||
    ( echo "clang-format differences detected"; exit -1 )
