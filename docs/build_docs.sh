#!/bin/bash

pushd $( dirname -- "$0"; )
docker run --user "$(id -u)":"$(id -g)" --volume "$PWD/..":/numidium numidium_doc \
    sphinx-build /numidium/docs/source /numidium/docs/build
popd
