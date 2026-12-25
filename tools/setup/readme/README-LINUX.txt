ON LINUX   (read README.txt first)


1. GET THE GAME'S LINUX VERSION
   The headset app is made from the native Linux version. If the game is installed and does not run through Proton, you have it: go on to 2.
   Otherwise, either
   - in Steam: the game's Properties, Compatibility, clear "Force the use of a specific Steam Play compatibility tool", and let it update; or
   - keep what you have and download it beside that: open   steam://open/console   in a browser, and enter in its box, one after the other
          download_depot 214490 214502 636245117775294378          (122 MB)
          download_depot 214490 214503 3949263265395451999         (22 GB)
     waiting for "Depot download complete" each time.


2. MAKE THE APP
   Extract the zip where 5 GB are free, connect the headset by USB, and in a terminal in its folder:
          ./isolation.sh
   It finds the files and does the rest. If it is stopped, start it again: it goes on from where it was.


OPTIONS
   ./isolation.sh --check                    only check the game's files
   ./isolation.sh --no-install               only make the app: work/isolation-first-level.apk
   ./isolation.sh --install-only             install the app made before
   ./isolation.sh --game /a --game /b        where the files are, if they are not in Steam's folders
   ./isolation.sh --work /somewhere          make everything there
   ./isolation.sh --jobs 4                   compile fewer files at once (if the PC runs out of memory)
   ./isolation.sh --help                     all of them


IF SOMETHING GOES WRONG
   "Not found", though both downloads are done    Give the two folders that Steam's console named, with --game for each.
   "Not as Steam has them"                        Verify the installed files in Steam, or enter the download_depot line again.
   The headset shows as "no permissions"          Your user may not use it: install your distribution's Android udev rules (often
                                                  "android-udev-rules" or "android-sdk-platform-tools-common"), then connect it again.
   It keeps waiting for the headset               Put it on and allow this PC. Another cable or USB port often helps: some only charge.
