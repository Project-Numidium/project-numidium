========================
Install Project Numidium
========================

Build from source
=================

Get the source from the `Project Numidium repository <https://gitlab.com/house-aeternus/project-numidium>`_.
Distribution packages for OpenMW install the upstream engine. For Project Numidium,
use this project's source and CMake targets.

After installing the build dependencies, configure a build directory and build the
game and launcher. For example, with a multi-configuration generator run

.. code-block:: console

    $ cmake -S . -B build
    $ cmake --build build --config RelWithDebInfo --target numidium numidium-launcher

Run ``numidium-launcher`` to select the game data. See :doc:`install-game-files`.

Configuration and saves
=======================

Project Numidium reads ``numidium.cfg`` and stores user data separately from OpenMW.
On Windows the default directory is ``Documents\My Games\Project Numidium``.
See :doc:`../../reference/modding/paths` for the locations on each platform.

The game content and save file extensions are unchanged. Scripts using the v2
Luau global should use ``Numidium``. Legacy modules use the ``numidium.`` prefix,
for example ``require('numidium.core')``.
