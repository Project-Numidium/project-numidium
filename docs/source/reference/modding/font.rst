Fonts
#####

Default UI font and font used in magic scrolls are defined in ``numidium.cfg``:

.. code-block:: numidiumcfg
  :caption: numidium.cfg

  fallback=Fonts_Font_0,MysticCards
  fallback=Fonts_Font_2,DemonicLetters

When there are no ``Fonts_Font_*`` lines in user's ``numidium.cfg``, built-in TrueType fonts are used.
Font used by console and another debug windows is not configurable (so ``Fonts_Font_1`` is unused).

Morrowind .fnt fonts
--------------------

Morrowind uses a custom ``.fnt`` file format. It is not compatible with the Windows Font File ``.fnt`` format.
To our knowledge, the format is undocumented. Project Numidium can load this format and convert it on the fly into something usable
(see font loader `source code <https://gitlab.com/OpenMW/openmw/blob/master/components/fontloader/fontloader.cpp>`_).
You can use --export-fonts command line option to write the converted font
(a PNG image and an XML file describing the position of each glyph in the image) to the current directory.

They can be used instead of TrueType fonts if needed by specifying their ``.fnt`` files names in the ``numidium.cfg``. For example:

.. code-block:: numidiumcfg
  :caption: numidium.cfg

  fallback=Fonts_Font_0,magic_cards_regular
  fallback=Fonts_Font_2,daedric_font

In this example Project Numidium will search for ``magic_cards_regular.fnt`` and ``daedric_font.fnt`` in the ``Fonts`` folder in data directories.
If they are not found, built-in TrueType fonts will be used as a fallback.
Note that an import wizard copies values from ``Morrowind.ini``, so bitmap fonts will be used after import.
If such behaviour is undesirable, ``Fonts_Font*`` entries should be removed from ``numidium.cfg``.

TrueType fonts
--------------

Unlike vanilla Morrowind, Project Numidium directly supports TrueType (``.ttf``) fonts. This is the recommended fonts format.
Project Numidium has build-in TrueType fonts: MysticCards, DemonicLetters and DejaVuLGCSansMono, which are used by default.
TrueType fonts are configured via ``numidium.cfg`` too:

.. code-block:: numidiumcfg
  :caption: numidium.cfg

  fallback=Fonts_Font_0,MysticCards
  fallback=Fonts_Font_2,DemonicLetters

In this example, Project Numidium will scan ``Fonts`` folder in data directories for ``.nfont`` files.
These files are XML files with schema provided by MyGUI. Project Numidium uses ``.nfont`` files which name (without extension) matches ``numidium.cfg`` entries.

It is also possible to adjust the font size via ``settings.cfg`` file:

.. code-block:: ini
  :caption: settings.cfg

  [GUI]
  font size = 16

The ``font size`` setting accepts clamped values in range from 12 to 18.

Any Size property in the ``.nfont`` file has no effect because the engine overrides it.

The engine automatically takes UI scaling factor into account, so don't account for it when tweaking the settings.
