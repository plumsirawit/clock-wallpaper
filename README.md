# clock-wallpaper

The Fraumünster clock in Zürich as a live Hyprland wallpaper. The hands follow the system clock. The sky, sun,
moon (with phase), stars and light on the tower follow the real sun and moon positions over Zürich, and a
spotlight fades in at dusk.

    make                                    # needs wayland, EGL/GLES 3.2, libpng, wayland-protocols
    ./clock-wallpaper                       # run as wallpaper (any wlr-layer-shell compositor)
    ./clock-wallpaper --zoom 1.4            # closer to the clock
    ./clock-wallpaper --spotlight 0.6       # dimmer night light
    ./clock-wallpaper --render out.png --at 2026-06-21T21:20   # preview any moment

`--lat`, `--lon` and `--heading` (the compass direction the camera faces, 272 by default) move the sun.
The default heading is an estimate from the shadows in the photo.

- `src/scene.frag`: sky, clouds, relighting, 3D clock face and hands. `src/main.c`: Wayland, astronomy, atmosphere.
- `tools/hands.py`, `tools/dial.py`: outlines of the hands and numerals, dial colours; their 3D shape is in `scene.frag`.
  `dial.py` reads the `_dial_clean.png` that `assets.py` writes to its output folder.
- `tools/upscale.py`, `tools/assets.py`: turn `clock.webp` into `assets/` (only needed to rebuild them).
  Upscaling model: [4xNomosWebPhoto_esrgan](https://github.com/Phhofm/models/releases/tag/4xNomosWebPhoto_esrgan);
  crops `790 20 410 1132` (tower) and `50 920 670 232` (roof).
