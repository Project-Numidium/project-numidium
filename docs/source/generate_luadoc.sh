#!/bin/bash

DOCS_SOURCE_DIR="$( cd "$( dirname "${BASH_SOURCE[0]}" )" &> /dev/null && pwd )"
FILES_DIR=$DOCS_SOURCE_DIR/../../files
OUTPUT_DIR=$DOCS_SOURCE_DIR/reference/lua-scripting/generated_html

if ! command -v numidiumluadocumentor &> /dev/null
then
    if [ -f /.dockerenv ] || [ -f /home/docs/numidium_luadoc_docker ]; then
        ./install_luadocumentor_in_docker.sh
    fi
fi

PATH=$PATH:~/luarocks/bin
eval "$(luarocks path)"

if ! command -v numidiumluadocumentor &> /dev/null
then
    echo "numidiumluadocumentor not found; See README.md for installation instructions."
    exit
fi

rm -f $OUTPUT_DIR/*.html

data_paths=$($DOCS_SOURCE_DIR/luadoc_data_paths.sh)

cd $FILES_DIR/lua_api
numidiumluadocumentor -f doc -d $OUTPUT_DIR numidium/*lua
cd $FILES_DIR/data
for path in $data_paths
do
  numidiumluadocumentor -f doc -d $OUTPUT_DIR $path
done
