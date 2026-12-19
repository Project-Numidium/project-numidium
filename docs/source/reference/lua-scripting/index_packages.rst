########
Packages
########

.. include:: version.rst

.. toctree::
    :hidden:

    ambient <numidium_ambient>
    animation <numidium_animation>
    async <numidium_async>
    camera <numidium_camera>
    content <numidium_content>
    core <numidium_core>
    debug <numidium_debug>
    input <numidium_input>
    markup <numidium_markup>
    menu <numidium_menu>
    nearby <numidium_nearby>
    postprocessing <numidium_postprocessing>
    self <numidium_self>
    storage <numidium_storage>
    types <numidium_types>
    ui <numidium_ui>
    util <numidium_util>
    vfs <numidium_vfs>
    world <numidium_world>

**API packages**

API packages provide functions that can be called by scripts. I.e. it is a script-to-engine interaction.
A package can be loaded with ``require('<package name>')``.
It can not be overloaded even if there is a lua file with the same name.
The list of available packages is different for global and for local scripts.
Player scripts are local scripts that are attached to a player.

.. include:: tables/packages.rst
