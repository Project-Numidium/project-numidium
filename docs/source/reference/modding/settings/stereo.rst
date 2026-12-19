Stereo Settings
###############

.. numidium-setting::
   :title: stereo enabled
   :type: boolean
   :range: true, false
   :default: false

   Enable/disable stereo view. This setting is ignored in VR.

.. numidium-setting::
   :title: multiview
   :type: boolean
   :range: true, false
   :default: false

   If enabled, Project Numidium will use the :code:`GL_OVR_MultiView` and :code:`GL_OVR_MultiView2` extensions where possible.

.. numidium-setting::
   :title: shared shadow maps
   :type: boolean
   :range: true, false
   :default: true

   Use one set of shadow maps for both eyes.
   Will likely be significantly faster than the brute-force approach of rendering a separate copy for each eye with no or imperceptible quality loss.

.. numidium-setting::
   :title: allow display lists for multiview
   :type: boolean
   :range: true, false
   :default: true

   If false, Numidium-VR will disable display lists when using multiview. Necessary on some buggy drivers, but may incur a slight performance penalty.

.. numidium-setting::
   :title: use custom view
   :type: boolean
   :range: true, false
   :default: false

   If false, the default OSG horizontal split will be used for stereo.
   If true, the config defined in the :ref:`[Stereo View]<Stereo View Settings>` settings category will be used.

   .. note::
      This option is ignored in VR, and exists primarily for debugging purposes

.. numidium-setting::
   :title: use custom eye resolution
   :type: boolean
   :range: true, false
   :default: false

   If true, overrides rendering resolution for each eye.

   .. note::
      This option is ignored in VR, and exists primarily for debugging purposes
