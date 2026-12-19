Saves Settings
##############

.. numidium-setting::
   :title: autosave
   :type: boolean
   :range: true, false
   :default: true
   :location: :bdg-info:`In Game > Options > Prefs`

   Enables automatic world snapshots in single-player sessions.

.. numidium-setting::
   :title: max quicksaves
   :type: int
   :range: >0
   :default: 1
   :location: :bdg-success:`Launcher > Settings > Miscellaneous`

   Number of quicksave snapshots to retain. The automatic snapshot has its own slot.
   If greater than 1, quicksaves are created sequentially.
   When the max is reached, the oldest quicksave is overwritten on the next quicksave.