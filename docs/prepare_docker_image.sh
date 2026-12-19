#!/bin/bash

pushd $( dirname -- "$0"; )
docker build -t numidium_doc .
popd
