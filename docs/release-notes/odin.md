## 1.1.0

- **Internal resolution** (Settings > Display, and for each game): the 3D drawn at 2, 3 or 4 times the board's
  resolution, 1280 x 960, 1920 x 1440 or 2560 x 1920, for all 14 games. Native, as in 1.0.0, is the standard one. It
  changes at once in the Hikaru and PowerVR games; the Gaelco 3D games and Rolling Extreme started at Native change
  the next time they start
- **2D pictures** (Settings > Display): how scores, text and the games' own menus are drawn above Native. Sharp is as
  fine as the 3D; Aligned and Original close the thin lines that can show between their pieces
- **Scanlines and integer scaling** go by the board's own lines at every internal resolution
- **ATV Track's vibration** is half as strong as in 1.0.0 (Settings > Controls > Vibration still lowers it further)
- **Less work a frame** in the Hikaru games: a check of each frame meant only for debugging is off
- The log says how long the GPU takes for a frame, and at which internal resolution
