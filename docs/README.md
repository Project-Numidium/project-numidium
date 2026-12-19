# Building Project Numidium documentation

## Building in Docker (the recommended way)

### Preparing Docker image

Run the following commands from Project Numidium source directory to build a new Docker image `numidium_doc`:
```bash
cd docs
docker build -t numidium_doc .
cd ..
```

(or run script `docs/prepare_docker_image.sh`)

This step needs to be repeated only if any dependencies were changed.

The image is based on Ubuntu 22.04 and installs the system tools and Python packages required to build the documentation. The bundled installation script builds Lua 5.1 and LuaRocks and installs a pinned version of numidiumluadocumentor.

### Generating HTML

Run the following command from Project Numidium source directory to generate the documentation:
```bash
docker run --user "$(id -u)":"$(id -g)" --volume "$PWD":/numidium numidium_doc \
    sphinx-build /numidium/docs/source /numidium/docs/build
```

(or run script `docs/build_docs.sh`)

To view the generated documentation just open `docs/build/index.html` in a browser.

## Building without Docker (an alternative way)

Building documentation without Docker is more complicated as it requires multiple dependencies.

### Installation of required python packages

From Project Numidium source directory
```bash
pip3 install -r docs/requirements.txt
```

### Installation of numidiumluadocumentor:

**Debian/Ubuntu**

```bash
sudo apt install luarocks
git clone https://gitlab.com/ptmikheev/openmw-luadocumentor.git
cd numidium-luadocumentor/luarocks
luarocks --local pack numidiumluadocumentor-0.2.0-1.rockspec
luarocks --local install numidiumluadocumentor-0.2.0-1.src.rock
```

**Windows**

- install LuaRocks (heavily recommended to use the standalone package)
  https://github.com/luarocks/luarocks/wiki/Installation-instructions-for-Windows
- `git clone https://gitlab.com/ptmikheev/openmw-luadocumentor.git`
- `cd numidium-luadocumentor/luarocks`
- open "Developer Command Prompt for VS <2017/2019>" in this directory and run:
```bash
luarocks --local pack numidiumluadocumentor-0.2.0-1.rockspec
luarocks --local install numidiumluadocumentor-0.2.0-1.src.rock
```

### Generating HTML

Run the following command from Project Numidium source directory to generate the documentation:
```bash
sphinx-build docs/source docs/build
```
