## 1.0.0

The first release of OdinStation for jailbroken PS5 consoles: Odin's emulation of the Sega Hikaru and Gaelco 3D arcade
boards, drawn with Vulkan and opening on a shelf of the games' title screens.

- **Sega Hikaru**: Air Trix, Brave Firefighters, NASCAR Arcade, Planet Harriers, Star Wars Racer Arcade and
  Virtual-On Force
- **Gaelco**: Radikal Bikers, Speed Up, Surf Planet and Football Power (Gaelco 3D), ATV Track, Gaelco Football and
  Smashing Drive (PowerVR), and Rolling Extreme
- **Vulkan on the PS5** through RADV: 120 Hz output with VRR, paced to each board's own frame rate
- **A game shelf** after StubStation-PS5's: one entry per game with its versions in a version menu (USA first),
  title screens, details, number of players, themes, settings and translations
- **Themes**: Asgard, the app's own aurora sky, plus Graphite, Neon Arcade, Sunset, Midnight and Silver
- **Games on NFS shares**, copied to the console with a progress bar as a game starts
- **DualSense controls**: every game's buttons named and described, per-game remapping on the game menu's Buttons
  page, motion-sensor aiming in Brave Firefighters (L3 re-centres), gear levers on R1/L1, twin sticks in
  Virtual-On Force and ball kicks on the right stick in the football games
- **Game menu** (hold L3 + R3): Enable Test Menu, buttons, screenshot, settings, reset and quit to shelf, with Reset
  and Quit to shelf confirmed with X
- **Enable Test Menu** (the game menu, off for every game at first): D-pad up presses the board's TEST button and
  D-pad down its SERVICE button
- **Screenshots** kept as a game's title screen on the shelf, its picture in Details, or a file
- **Button help** at the bottom left as each game starts (Settings > Controls > Help when a game starts)
- **Force feedback** on the DualSense's motors, from the cabinets' wheel, seat, platform and nozzle motors
  (Settings > Controls > Vibration)
- **Trigger effects**: R2 and L2 firm up like pedals in NASCAR Arcade, Speed Up and ATV Track (Settings > Controls >
  Trigger effects), or one feel in every game
- **Air Trix**: calibrate the board once in GAME TEST MODE (the Buttons page says how)
- **Operator settings kept**: each board's EEPROM (difficulty, coinage, high scores) is saved for each game

Not in yet: the cabinet link.

Needs a jailbroken PS5 with etaHEN or kstuff, and ShadowMountPlus. Install: copy the `PPSA98649` folder to
`/data/homebrew/` and set its permissions to `777`, then put your ROM sets in `/data/OdinStation/games/` (the Hikaru
games also need `hikaru.zip` and `mie.zip`). No ROMs or game pictures are included: use your own.

Credits: Réda Chérif-Touil for Odin, StubStation-PS5's interface after SwanStationPS5 by AngelXex, and RADV (Mesa)
ported to the PS5 by Mihawk-99. GPL-3.0.
