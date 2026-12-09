SKIFF ON THE RASPBERRY PI BOX
============================

The same SKIFF as on the Brick - every effect, preset, VIEW style and patch -
running on a Raspberry Pi 4. It turns on straight into SKIFF and powers off
from the controller.


WHAT YOU NEED
-------------
- Raspberry Pi 4 (1GB is plenty), with its stick-on heatsinks fitted
- a microSD card, 8GB or more (everything on it gets erased)
- your USB audio adapter
- a USB-C power supply or power bank that gives 3A (15W or more)
- for now: a monitor or TV, a micro-HDMI to HDMI cable, and an Xbox
  controller (or any USB game controller, or a USB keyboard)


PUTTING SKIFF ON THE CARD (once)
-------------------------------
1. On GitHub, open the SKIFF project, then Actions, then the newest
   "Build SKIFF" run with a green tick. Under Artifacts, download
   skiff-pi-image. Unzip it: inside is skiff-pi.img.xz (leave that as it is).

2. Install Raspberry Pi Imager on your computer (raspberrypi.com/software).
   - Device: Raspberry Pi 4
   - Operating system: scroll down to "Use custom" and pick skiff-pi.img.xz
   - Storage: your microSD card
   When it asks about OS customisation settings, choose NO.
   Write the card, then take it out.


FIRST POWER-ON
--------------
1. Card into the Pi (underneath, contacts facing the board).
2. Plug in the USB audio adapter and the controller (with its USB cable),
   into any of the four USB ports.
3. Micro-HDMI cable into the port next to the USB-C power socket, other
   end into the monitor.
4. Power in last. The first start takes a minute or two (the card is set up
   to use all its space, and the Pi may restart once by itself). After that,
   SKIFF comes up in about 20 seconds.

Synth into the adapter, headphones out of the adapter, same as on the Brick.


THE XBOX CONTROLLER
-------------------
Everything works as on the Brick; the buttons line up like this:

    D-pad                     D-pad
    A  B  X  Y                A  B  X  Y
    LB / RB                   L1 / R1
    LT / RT                   L2 / R2
    View (two squares)        Select
    Menu (three lines)        Start
    Xbox button               screen brightness

Hold View (Select) for the quick guide, as on the Brick.

The sticks: the left one moves around like the D-pad. The right one is WARP,
like a Kaoss pad over the whole sound: left slows it down like a tape, right
speeds it up, up smears it into a wash, down darkens it; let go and it glides
back. Click the right stick to hold the warp where it is.


POWERING OFF
------------
Select + Start (View + Menu), then A. SKIFF saves everything and the Pi shuts
down. Wait until the green light on the Pi stops flickering (about 10
seconds), then unplug.

Pulling the power while SKIFF is running is usually fine (it saves your
settings every few seconds), but powering off first is kinder to the card.


THE CHIP'S HEALTH
-----------------
Top right, where the Brick shows its battery, the Pi box shows its chip's
temperature (CHIP). Around 40-60C is normal.
- Amber: getting hot. SKIFF warns you if the Pi starts slowing itself down.
- POWER LOW: the charger or power bank can't keep up. Use one that gives
  3A / 15W or more - a weak one causes crackles and restarts.
The quick guide shows the same at the bottom.


SETTINGS
--------
Put the card in your computer: a small drive called "bootfs" appears. On it,
skiff-controls.cfg holds SKIFF's settings (sound buffer, button labels, VIEW
timing). Edit it with any text editor; changes take effect at the next
power-on. Your patches stay safely on the Pi's side of the card.

After SKIFF stops, a copy of its log (skiff-log.txt) is also put on bootfs,
handy if something needs looking into.


UPDATING SKIFF
-------------
Without rewriting the card (your patches are kept):
1. On GitHub, download the skiff-pi artifact from the newest run and unzip it.
2. Put the card in your computer. On the bootfs drive, make a folder named
   skiff-update and copy everything from the unzipped "skiff" folder into it.
3. Card back in the Pi, power on. SKIFF installs the update and removes the
   folder.


IF SOMETHING'S NOT RIGHT
------------------------
- No picture: try the other micro-HDMI port, and check the monitor's input.
  SKIFF keeps trying, so a screen plugged in later still works.
- Crackles: in skiff-controls.cfg, change buffer = 256 to buffer = 512.
- The controller does nothing: use its USB cable. (Wireless pairing is
  coming in a later update.)
- A keyboard's Esc key quits SKIFF to a text login (user skiff, password
  skiff); type  sudo reboot  to go back into SKIFF.
