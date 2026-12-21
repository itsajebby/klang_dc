# Installing KLANG!

KLANG! reads **your** Xbox Halo: Combat Evolved disc image and builds a Dreamcast disc image from it. Nothing from Halo
is in the app. Download it from this repository's **Releases** page.

## Mac

1. Download the Mac app and unzip it.
2. Open **KLANG!** (macOS 11 or later). The first time, macOS may block it: right-click it, choose **Open**, then
   **Open** again.

## Windows

1. Download **`KLANG-0.1-setup.exe`** and run it.
2. Windows may warn "Windows protected your PC", because the installer isn't code-signed yet. Click **More info**, then
   **Run anyway**.
3. Open **KLANG!** from the Start menu.

## Linux

1. Download **`KLANG-0.1-x86_64.AppImage`**.
2. Make it executable (right-click → Properties → "Allow executing as program", or `chmod +x KLANG-0.1-x86_64.AppImage`).
3. Double-click it to open **KLANG!**. If it doesn't open, run `sudo apt install libfuse2` (Ubuntu/Debian) first.

# Building your disc

1. In KLANG!, choose **HOME**, then **MULTIPLAYER**.
2. **IMAGE:** pick your Xbox Halo disc image. It should say "Halo (USA)" with a tick.
3. **FORMAT:** **CDI** (one file) or **GDI** (a folder). **SAVE TO:** where the disc goes (by default a `KLANG` folder
   in your home folder).
4. Press **BUILD**. It takes about 5 to 7 minutes on a modern computer, longer on older ones. If it's interrupted,
   press BUILD again with the same folder and it picks up where it left off.
5. When it says **READY**, press **SHOW** to open the folder with your disc,
   `Halo Combat Evolved (Multiplayer Beta 0.1).cdi`.

Then copy the `.cdi` into a new folder on your GDEMU's SD card, as you would any disc.

## Updates

KLANG! checks this repository for a new release when it starts, and sends nothing about you. A new release means
building a new disc. The maps it already made are kept and reused when the update doesn't change how maps are made,
which makes the rebuild much quicker; if it does change them, KLANG! converts them again.

If anything goes wrong, open an issue with the last lines KLANG! showed and the `halo-dc-build.log` file from the folder
you saved to.
