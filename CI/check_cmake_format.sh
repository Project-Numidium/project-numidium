#!/bin/bash
set -euo pipefail

if git grep -nI -P '^\s*\t' -- ':(exclude)extern/' 'CMakeLists.txt' '*/CMakeLists.txt' '*.cmake'; then
    echo 'Use spaces for CMake indentation.'
    exit 1
else
    [[ $? == 1 ]]
fi
