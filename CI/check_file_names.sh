#!/bin/bash
set -euo pipefail

git ls-files -z -- ':(exclude)extern/' '*.cpp' '*.hpp' '*.h' |
    while IFS= read -r -d '' file; do
        if [[ ! ${file##*/} =~ ^[a-z0-9]+\.(cpp|hpp|h)$ ]]; then
            echo "Use lowercase letters and digits in C++ filenames: $file"
            exit 1
        fi
    done
