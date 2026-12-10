SKIFF ON THE STOCK TRIMUI SYSTEM (BRICK PRO)
===========================================

The same SKIFF as on the Brick - every effect, preset, VISUAL style and patch -
as an app on the system your Brick Pro came with. The Brick Pro's screen has
the same 1024 x 768 pixels as the Brick, so everything is drawn exactly the
same, just bigger.


PUTTING IT ON
-------------
1. On GitHub, open the SKIFF project, then Actions, then the newest
   "Build SKIFF" run with a green tick. Under Artifacts, download
   skiff-trimui-stock and unzip it. Inside is a folder called Apps.
2. Put the Brick Pro's SD card in your computer. Copy the Apps folder onto
   the card (the top of the card), and say yes if it asks to merge folders.
   That adds three apps: SKIFF, SKIFF BUTTONS and SKIFF MIC TEST.
3. Card back in, then open Apps on the Brick Pro and start SKIFF.

Plug the USB audio adapter into the Brick Pro's USB-C port, same as on the
Brick: synth into the adapter, headphones out of the adapter.


THE FIRST START: BUTTONS
------------------------
If SKIFF doesn't already know the Brick Pro's controls, it asks you to press
each one: the D-pad, A B X Y, the shoulders, Select, Start, then the two
sticks. Press each one when it asks. Anything the pad doesn't have skips by
itself after a few seconds. It only asks once; the answers are kept in
pad.cfg.

If a button ever feels wrong, open SKIFF BUTTONS from the Apps menu to do it
again. (After updating to 3.1, run it once more so SKIFF learns the left-stick
click.)


THE STICKS
----------
LEFT STICK   moves around SKIFF just like the D-pad (hold to keep moving).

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


A SYNTH OVER USB (ONE CABLE, NO ADAPTER)
----------------------------------------
A synth that sends its sound over USB (the FM-1 with Tonitor, set to
USB STEREO) can plug straight into the Brick Pro: sound and MIDI on one
cable, and you listen on the Brick Pro's own headphone jack.
- Plug the synth in BEFORE starting SKIFF.
- Turn the synth's MASTER down so its own speaker stays quiet (the USB
  sound doesn't change with MASTER).
- USB sound is quiet: raise the input trim with R2 (it goes up to +36).
The synth and the Brick Pro keep time with separate clocks. SKIFF quietly
matches them, so there are no clicks. skiff-log.txt notes how it's going
("sound so far: gaps 0, jumps 0, ...").

If the sound arrives unevenly (a gap), SKIFF fades it out and back in over
2 ms so it doesn't pop, and adds a little extra buffer (the "cushion" in the
log) so it doesn't happen again. The cushion is remembered in cushion.txt
for the same adapter and buffer size, so the next session starts settled.
Delete cushion.txt to let it learn from scratch.

While SKIFF runs it holds the processor at full speed and stops it napping,
because the stock system's power saving can stall the sound long enough to
pop. It uses a little more battery. Everything goes back to normal when
you quit; launch-log.txt shows the settings before, during and after.


IF SOMETHING'S NOT RIGHT
------------------------
SKIFF keeps two notes in its folder on the card (Apps/SKIFF):
  launch-log.txt   what the system looked like when SKIFF started, including
                   anything that was still playing sound
  skiff-log.txt    what SKIFF saw: the pad, the sound devices, any problems
Send those and it can be fixed quickly.

Coming from RACK (the old name)? On its first start SKIFF copies your
patches, settings and button setup across from Apps/RACK. Once it's working
you can delete the RACK and RACK BUTTONS folders from Apps.

Your patches are in Apps/SKIFF/patches.txt. Copy it to keep it safe, or copy
your Brick's patches.txt here to bring your patches across.


SKIFF MIC TEST
--------------
A third app, SKIFF MIC TEST, checks the Brick Pro's built-in mic for the
coming CATCH mode. Unplug the adapter, open it from Apps and follow the
screen: settle, 3 seconds of quiet, 8 seconds of sound. Nothing plays back.
It writes mictest.wav and mictest-report.txt into the SKIFF app folder
(Apps/SKIFF).
