#!/bin/bash
set -euo pipefail

if git grep -lI $'\xEF\xBB\xBF' -- ':(exclude)extern/'; then
    echo 'Save these files as UTF-8 without a BOM.'
    exit 1
else
    [[ $? == 1 ]]
fi
