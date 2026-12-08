NIMBUS

A pocket effects box for the TrimUI Brick. Your synth goes in through a
USB-C audio adapter, through a chain of up to six effects made for ambient,
drone and meditative music, and out to headphones or a speaker.

CONNECTING
Plug the USB-C audio adapter into the Brick. Synth out -> the adapter's
input (pink). Headphones or speaker -> the adapter's output. Launch Nimbus.
The adapter can also be plugged in after launch. Start with the synth's
volume low-ish and use L2 / R2 (input trim) so the IN meter stays out of
the amber.

THE CHAIN
Six slots in a row, left to right, like pedals. Sound flows from IN through
slot 1, 2 ... 6 to OUT, so the order matters: a reverb after a delay sounds
different from a delay after a reverb. Effects you switch off ring out
naturally instead of cutting dead.

CONTROLS
Left / Right        choose a slot
Up / Down           choose a setting
L1 / R1             turn the setting down / up (hold to sweep)
A                   effect on / off
B                   tap tempo (delays, Tide), or the effect's action
                    (Freeze: catch the sound / let it go)
X                   choose the effect for this slot
Y + Left / Right    move the effect along the chain
Y (tap)             reset the setting to its default
L2 / R2             input trim
Start               mute / unmute
Select + L1 / R1    previous / next patch
Select + X          patch list: A load, Y save here (press twice), B back
Select + A          save over the current patch (press twice)
Select + L2 / R2    output level
Select + B          input: auto / stereo / left / right / mono
Select + Y          output: ADAPTER (the cable) / BRICK (its speaker)
Select + Up / Down  screen brightness (also the Menu button)
Select (hold)       show the controls, and what's connected
Select + Start      quit

THE EFFECTS
Reverb      HALL       a deep, softly moving space
            SHIMMER    reverb that climbs into glowing octaves
Delay       TAPE ECHO  warm repeats on a wobbling tape loop
            REVERSE    plays what you just played backwards
Modulation  CHORUS     lush three-voice ensemble
            TIDE       slow swells drifting across the stereo
Filter      DRIFT      resonant filter that wanders on its own
Texture     TAPE AGE   a worn cassette: wobble, warmth and hiss
Strange     FREEZE     B catches the sound and holds it forever
            RESONATOR  four tuned strings ring with your sound

PATCHES
30 patch slots; the first 10 come set up. A * after the patch name means
you've changed something since loading it. Patches live in patches.txt
(plain text, safe to back up). Nimbus also remembers exactly where you
left off in state.txt.

SETTINGS
controls.cfg: buffer size (lower = less delay), audio devices, buttons.

OUTPUT
Select + Y switches between the adapter's headphone jack and the Brick's
speaker. Nimbus remembers the choice. If the adapter is unplugged it falls
back to the speaker, and goes back to the adapter when it returns.

If something's wrong, send nimbus-log.txt from this folder.
