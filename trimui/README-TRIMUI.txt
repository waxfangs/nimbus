RACK ON THE STOCK TRIMUI SYSTEM (BRICK PRO)
===========================================

The same RACK as on the Brick - every effect, preset, VIEW style and patch -
as an app on the system your Brick Pro came with. The Brick Pro's screen has
the same 1024 x 768 pixels as the Brick, so everything is drawn exactly the
same, just bigger.


PUTTING IT ON
-------------
1. On GitHub, open the RACK project, then Actions, then the newest
   "Build RACK" run with a green tick. Under Artifacts, download
   rack-trimui-stock and unzip it. Inside is a folder called Apps.
2. Put the Brick Pro's SD card in your computer. Copy the Apps folder onto
   the card (the top of the card), and say yes if it asks to merge folders.
   That adds two apps: RACK and RACK BUTTONS.
3. Card back in, then open Apps on the Brick Pro and start RACK.

Plug the USB audio adapter into the Brick Pro's USB-C port, same as on the
Brick: synth into the adapter, headphones out of the adapter.


THE FIRST START: BUTTONS
------------------------
If RACK doesn't already know the Brick Pro's controls, it asks you to press
each one: the D-pad, A B X Y, the shoulders, Select, Start, then the two
sticks. Press each one when it asks. Anything the pad doesn't have skips by
itself after a few seconds. It only asks once; the answers are kept in
pad.cfg.

If a button ever feels wrong, open RACK BUTTONS from the Apps menu to do it
again. (After updating to 3.1, run it once more so RACK learns the left-stick
click.)


THE STICKS
----------
LEFT STICK   moves around RACK just like the D-pad (hold to keep moving).

RIGHT STICK  is WARP, like a Kaoss pad over the whole sound:
             left   slows it down, like a tape winding down
             right  speeds it up
             up     smears it into a wash
             down   darkens it
             Let go and it glides back to normal.
CLICK EITHER STICK  holds the warp where it is; click again to let go.
             (The left one is easiest while your right thumb holds the warp.)

A small pad appears at the top right while you warp, showing where the stick
is and what the warp is doing.

WARP MODES   hold Select and click a stick to change mode (it's remembered):
             TAPE     left slow / right fast, up wash / down dark
             FILTER   left low-pass / right high-pass, up = resonance
             STUTTER  left long repeats / right tiny glitches, up chops,
                      down drops the pitch
             DUB      echo time left to right, up = more repeats (they ring
                      on after you let go)
             SCRUB    freezes the last few seconds; left goes further back,
                      up sprays grains
             PITCH    -12 to +12 semitones, up = shimmer, down = some dry

GESTURE LOOP hold the left stick click, move the right stick, let go: your
             movement repeats by itself. Click a stick to stop it.

THE MODULE LIST (when changing a module)
             left / right   one module (hold to glide)
             up / down      jump six at a time
             L1 / R1        the kind (REVERB, DELAY, ...)

Everything else is the same as the Brick: hold Select for the quick guide.


IF SOMETHING'S NOT RIGHT
------------------------
RACK keeps two notes in its folder on the card (Apps/RACK):
  launch-log.txt   what the system looked like when RACK started, including
                   anything that was still playing sound
  rack-log.txt     what RACK saw: the pad, the sound devices, any problems
Send those and it can be fixed quickly.

Your patches are in Apps/RACK/patches.txt. Copy it to keep it safe, or copy
your Brick's patches.txt here to bring your patches across.
