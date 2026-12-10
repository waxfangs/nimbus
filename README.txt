SKIFF

A pocket effects rack for the TrimUI Brick. Your synth goes in through a
USB-C audio adapter, through a chain of up to six effects made for ambient,
drone and meditative music, and out to headphones or a speaker.

CONNECTING
Plug the USB-C audio adapter into the Brick. Synth out -> the adapter's
input (pink). Headphones or speaker -> the adapter's output. Launch SKIFF.
The adapter can also be plugged in after launch. Start with the synth's
volume low-ish and use L2 / R2 (input trim) so the IN meter stays out of
the amber.

THE CHAIN
Six slots in a row, left to right, like pedals. Sound flows from IN through
slot 1, 2 ... 6 to OUT, so the order matters: a reverb after a delay sounds
different from a delay after a reverb. Effects you switch off ring out
naturally instead of cutting dead.

THE RACK
The screen is a small modular synth case. Your sound comes in through the
IN module on the left, runs down patch cables through the six effect
modules and leaves through the OUT module on the right. IN and OUT each
have a column of meter lights.

Every module comes from one of eight made-up makers, each with its own
house style (inspired by real modular makers, not copies of them):
  SILVERLINE  calm brushed aluminium     the spacious, gentle effects
  WESTWIND    cream, dark sections and   the strange and playful ones
              a different coloured knob
  IRONWORKS   black, pinstripes, a red   the heavy ones
              corner mark
  CLEARFIELD  black, crisp type and a    the practical tools
              coloured title band
  LANTERN     black with line drawings   the magical ones (FREEZE,
              and a ring that lights up  INFINITE, SHIMMER ...)
  MAGNETIC    brushed steel like a tape  the vintage ones, with a VU
              deck                       meter that moves with the sound
  STANDARD    plain grey, coloured caps  the classics
  NEBULA      bold colours and shapes    the loud, fun ones
The thin coloured stripe along each module's top shows its kind (blue for
reverbs, teal for delays and so on). Jacks are coloured by job: audio in
yellow, audio out green, CV blue; the red button is the X action.

On each module the big knob and the two small ones are its first three
settings, the switch and red light show whether it's on, and the three
small lights show how much sound is going through it. Adjusting an effect
pulls its module out of the case, with a little screen showing the
setting you're turning. New modules come from the catalogue, and your
patches are kept on the MEMORY module.

COMING FROM RACK, TACKLEBOX OR NIMBUS
SKIFF is the new name for RACK (Tacklebox and Nimbus before that). On its
first launch it copies your patches and settings across from the old rack
(or tacklebox, or nimbus) folder, so everything is where you left it. Once
it's working you can delete RACK.sh, RACK.sh.keys and the rack folder (and
any Tacklebox or Nimbus ones) from roms/ports.

CONTROLS
Pick an effect in the chain, then decide what to do with it.

In the chain
Left / Right        choose a slot
A                   menu: SETTINGS, CHANGE MODULE, MOVE, ON/OFF, REMOVE
                    (on an empty slot, A goes straight to the catalogue)
B                   effect on / off (tails ring out)
Down                adjust its settings
X                   tap tempo, or the effect's action
                    (Freeze: catch / let go, Infinite: hold / release)
L1 / R1             the tabs: CATCH / VISUAL

Adjusting settings
Up / Down           choose a setting
Left / Right        turn it (hold to sweep)
Y                   reset it to its default
B                   back to the chain

Moving an effect
Left / Right        carry it along the chain
A                   drop it here
B                   put it back where it was

Choosing a module (the catalogue)
Left / Right        walk along the modules (the list stops at each end)
Up / Down, L1 / R1  change the kind (reverb, delay ...)
A                   patch it in
Y                   favourite: a gold star goes on the module, and it
                    joins the FAVS tab, first along the top. Y again
                    takes it out. Favourites are remembered.
B                   close

Removing asks you to press A a second time, so nothing goes by accident.

Anywhere
L2 / R2             input trim
Start               mute / unmute
Select + L1 / R1    previous / next patch
Select + X          MEMORY (patches): A load, Y save here (and name it),
                    X surprise me, Select + Y rename, B back
Select + A          save over the current patch (press twice)
Select + L2 / R2    output level
Select + B          input: auto / stereo / left / right / mono
Select + Y          output: ADAPTER / LINE OUT / BRICK
Select + Up / Down  screen brightness (also the Menu button)
Select (hold)       show the controls, and what's connected
Select + Start      quit

STICKS AND WARP (Brick Pro, or any pad with two sticks)
Left stick         moves like the D-pad (hold to keep moving)
Right stick        WARP, like a Kaoss pad over the whole sound:
                   left slows it down like a tape winding down, right
                   speeds it up, up smears it into a wash, down darkens it.
                   Let go and it glides back to normal.
Click either stick hold the warp where it is; click again to let go
While you warp, a small pad at the top right shows the stick and the speed.

VISUAL
Press R1 in the rack to tab over to VISUAL (it used to be called VIEW):
thirteen geometric pictures that move with what you play. L1 (or B) tabs
back to the rack. The sound keeps going the whole time, and the effect chain doesn't change the pictures; they
follow the sound coming out. Each pitch range is measured against its own
recent loudest, so a quiet pad moves the picture as clearly as a loud one,
and silence leaves it sparse and still.

RASTER       scanlines lifted into rolling terrain by the sound
MANDALA      rings of stars turning in opposite directions
SPIROGRAPH   layered spirograph flowers; the note you hold sets the petals
TUNNEL       nested hexagons flowing toward you, twisting as it gets louder
LATTICE      a triangle grid rippling out from the centre
FLOWER       the flower of life, every circle breathing with its own range
POLYGONS     triangle to ten sides, nested, each growing with its range
LISSAJOUS    a grid of looping figures, one per range
HALO         a ring of spokes for the whole range of sound
HEX FIELD    a honeycomb whose tiles swell and light up from the middle
STRINGS      eleven strings swinging in their own shapes
CUBES        a little city of blocks rising with the sound
WEAVE        an endless maze of arcs that loosens into curls when it's loud

In VISUAL
Left / Right        style
Up / Down           colours: PRISM, EMBER, SEA, MOSS
A                   show / hide the info bar
Y                   DRIFT: every few minutes it eases to a new style and
                    colours by itself
L1 or B             back to the rack
Start, L2 / R2 and the Select combos work as usual.

Leave the rack alone for 3 minutes and SKIFF eases into VISUAL by itself; any
button brings the rack back. Change the minutes (or 0 for never) with
view_idle_minutes in controls.cfg. The style, colours and drift are
remembered.

Made to be easy on the eyes: nothing flashes. Every point of the screen can
only brighten or darken a little at a time, and so can every area of it,
however sudden the sound. Motion is slow, shapes that follow your notes change
gradually, styles and colours crossfade, and there are no large areas of
strong red. Even so, if you are sensitive to light or moving patterns, take
care, and stop if anything feels uncomfortable.

THE EFFECTS
Reverb      HALL        a deep, softly moving space
            SHIMMER     reverb that climbs into glowing octaves
            PLATE       bright, smooth studio shine
            BLOOM       a reverb that swells in slowly behind you
            SPRING      drippy, boingy amp-style spring tank
            INFINITE    X holds the reverb forever as a pad
            CATHEDRAL   a vast stone room with a long, dark tail
            CLOUD       a soft, swirling wash with no edges at all
            GHOST       reverse reverb that swells up into each note
            DARK        a reverb with a deep octave-down shadow
            CRYSTALS    backwards octave sparkles scattered into a reverb
Delay       TAPE ECHO   warm repeats on a wobbling tape loop
            REVERSE     plays what you just played backwards
            PING-PONG   echoes that bounce left and right
            BLUR ECHO   echoes that smear and melt into reverb
            MULTI-TAP   four echoes at once in rhythmic patterns
            PITCH ECHO  every repeat climbs or falls in pitch
            DUB ECHO    dark, gritty repeats; past 100% they feed on
                        themselves
            DUCK ECHO   echoes step back while you play and bloom out
                        when you stop
            CASCADE     harmonies that fall in one after another (X taps
                        the time)
            LAYERS      a long loop that builds up layers as each pass
                        fades and softens; X clears it
Modulation  CHORUS      lush three-voice ensemble
            TIDE        slow swells drifting across the stereo
            PHASER      slow, swirling sweeps
            TREMOLO     pulsing volume, from shimmer to throb
            FLANGER     jet-plane whoosh and metallic sweeps
            VIBRATO     wavering pitch, from gentle to seasick
            ROTARY      a spinning organ-speaker swirl
            ORBIT       the sound circles your head (best on headphones)
            ENSEMBLE    the thick, swirling ensemble of 70s strings
            FREQ SHIFT  moves every frequency by the same amount: bells,
                        ghosts, endless barber-pole spirals
            THROB       a lopsided, liquid uni-vibe pulse
            SPLIT TREM  lows and highs pulse in turn, like water (X taps it)
            SLICER      chops the sound in soft rhythmic patterns (X taps)
            PENDULUM    each new note swings side to side, then settles
Filter      DRIFT       resonant filter that wanders on its own
            VOWEL       makes the synth sing A, E, I, O, U
            ENVELOPE    a filter that opens the harder you play
            TILT EQ     one control from darker to brighter
            CUT         low and high cut: clear mud, tame fizz
            VACTROL     a low-pass gate: each note blooms, then mellows
            COMB        rings at a pitch, like a string or a metal tube
            S&H FILTER  jumps to a new random spot every step (X taps it)
            UNDERWATER  muffled and wobbly, with bubbles when you play louder
Texture     TAPE AGE    a worn cassette: wobble, warmth and hiss
            BITCRUSH    crunchy, low-fi digital grit
            VINYL DUST  an old record: crackle, pops and warp
            RADIO       a distant station fading under static
            WARMTH      gentle tube saturation: round and thick
            FUZZ        thick, woolly fuzz at a steady level
            OCEAN       a bed of waves and wind under you; FOLLOW lets
                        the sea rise with your playing
            HORIZON     moves the sound from close by to far away; WANDER
                        lets it drift by itself
            SEASONS     a year lasting minutes: bright, lush, dusty, still
Dynamics    SWELL       every note fades in like a bowed string
            COMPRESSOR  evens out the level for smooth pads
            GATE        silences hiss between notes (put it first)
            BREATH      slowly breathes in and out, or pumps (X taps it)
            SOFTEN      rounds off attacks so plucks turn into pads
            LIMITER     a ceiling nothing goes over; DRIVE pushes into it
Strange     FREEZE      X catches the sound and holds it forever
            RESONATOR   four tuned strings ring with your sound
            GRAINS      scatters the sound into a swarm of particles
            RING MOD    metallic, bell-like tones
            SMEAR       smears notes into each other like wet paint
            DOPPLER     the sound passes by you like a train
            STUTTER     catches slices and repeats them: glitches
            HARMONY     adds voices a fifth, octave or third away
            SUB OCTAVE  a deep drone an octave beneath
            CHOIR       turns the synth into ghostly voices
            STRETCH     slows what you played into a vast, endless smear
            MEMORY      moments from the last minute drift back
            WHALE       slow gliding pitch bends, like whale song
            PRISM       moves and spreads the sound's frequencies
            DRONE BED   hold a note and it hums it back as a drone that
                        stays when you stop, until you settle on another
            MICRO LOOP  X catches the last moment as a small loop, at
                        half speed or backwards if you like (just switched
                        on, it waits until it has heard enough)
            ARPEGGIO    steps your sound through octaves and fifths (X taps)
            BRAKE       X slows the sound to a stop like old tape; X again
                        spins it back up
            SHADOW      a second synth voice that follows your notes
            SYMPATHY    strings that tune themselves to what you've played
            REPLY       answers your last phrase when you stop playing
            SHEPARD     a sound that seems to rise (or fall) forever

PATCHES
100 patch slots. Slots 1-50 are ready-made presets, each a full chain of
three or four effects, all levelled to the same loudness so switching
doesn't jump in volume. 31-40 show off the newer effects, and 41-50 are
chains that turn into quite different things depending on what you play
into them. Slots 51-100 are yours. A * after the patch name
means you've changed something since loading it.

Saving: in the patch list pick a slot and press Y. A keyboard opens with a
name ready: the D-pad moves, A types, B deletes, Start (or DONE) saves,
Y cancels. Select + Y on a saved patch renames it.

Surprise me: press X in the patch list for a random chain of three or four
effects in a sensible order, levelled like the presets. Press X again for
another; Y saves one you like. Until saved it shows as NEW at the top.

If you had saved your own patches into slots that now hold presets (1-50),
they are moved up to 51 and beyond (SKIFF tells you where when it starts)
and the presets take their place. Nothing of yours is deleted.

Patches live in patches.txt (plain text, safe to back up). SKIFF also
remembers exactly where you left off in state.txt.

SETTINGS
controls.cfg: buffer size (lower = less delay), audio devices, buttons,
how long before VISUAL comes on by itself, and the volume pop-up.

VOLUME CUE
When you use the Brick's volume buttons, a small volume bar pops up at the
top and fades away, like the one in Knulli's menus. Knulli handles those
buttons itself, so SKIFF watches the volume instead; skiff-log.txt notes
which volume it found to follow. Turn it off with volume_popup = 0 in
controls.cfg.
The battery level shows at the top right (+ while charging, amber when low).

OUTPUT
Select + Y steps through ADAPTER (headphones or a speaker), LINE OUT (the
same jack, for an iPad or recorder) and BRICK (its own speaker). SKIFF
remembers the choice. If the adapter is unplugged it falls back to the
speaker, and goes back to the adapter when it returns.

INTO AN IPAD OR A RECORDER
Choose LINE OUT. It turns the adapter's own volume all the way up, so the
level is the same every time, and SKIFF's output LEVEL (Select + L2/R2)
becomes the only level control. The volume you had is put back when you
switch to ADAPTER or BRICK. Don't use LINE OUT into headphones: it's loud.

Setting the level: play the loudest part of your patch and watch PEAK at the
top (it shows how close the output is to the top, in dB; 0 is the most).
Somewhere around -12 to -6 is good. If it turns amber, bring LEVEL down a
little. Then set the input gain on the iPad or recorder so it peaks a little
below its own maximum. SKIFF has a soft limiter, so it never clips, but
leaving a little room sounds best.

Cables: the adapter's headphone jack carries a stereo line signal. A
recorder's 3.5 mm LINE IN takes it directly. An iPad needs a real line or
instrument input, such as a USB-C audio interface; a headset-style mic
adapter (a plug with four rings) expects a much quieter signal, is mono,
and will distort.

Hum: if you hear a hum or buzz, it's usually from both devices being on
chargers. Run the Brick on battery, or put a ground-loop isolator (a small,
cheap plug-in) between the two.

If something's wrong, send skiff-log.txt from this folder.

THE TABS
SKIFF has three tabs, shown along the bottom of the screen:
  CATCH   RACK   VISUAL
L1 and R1 move between them: from the rack, L1 goes to CATCH and R1 to
VISUAL; the other shoulder brings you back. MENU changes the brightness.

CATCH (in progress)
CATCH records a sound with the Brick's built-in mic. Press L1 in the rack to
tab over to it. While CATCH is open the rack goes quiet and the live input
rests.
  A           record; A again stops (up to 60 seconds)
  Up / Down   the level - if the meter turns red, turn it down. Past 31
              the Brick's digital BOOST takes over for even more.
  Y           input: the Brick's own mic, or the adapter's mic jack
              (shown when the adapter is plugged in)
  A           after recording: play the take / stop
  X           record again (the take is replaced)
  R1 or B     back to the rack (the take is kept until you record again)
Nothing plays while recording, so there's no feedback. Each take is made
louder so its loudest moment sits just under full volume (the amount shows
as +DB). The Brick's mic is small: get close to it. With the adapter, plug
a mic with a plain 3.5 mm plug into the pink jack and headphones into the
other; its level is set on the mic. When you leave CATCH, the Brick's own
mic settings go back to how they were. Trimming, sending
the take through your effects and saving it come next.

MIC TEST (for CATCH)
SKIFF MIC TEST checks the Brick's built-in mic, nothing else. Unplug the
adapter, start SKIFF MIC TEST from Ports, and follow the screen: about one
second to settle, 3 seconds of quiet, then 8 seconds of making sound (talk,
hum, clap, tap). Nothing plays back, so there's no feedback. It writes two
files into the skiff folder: mictest.wav (exactly what the mic heard) and
mictest-report.txt (speed, channels, levels, background hiss). SKIFF itself
is unchanged.
