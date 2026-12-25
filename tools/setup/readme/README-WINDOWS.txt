ON WINDOWS   (read README.txt first)


1. GET THE GAME'S LINUX VERSION
   The headset app is made from the Linux version, which Steam lets every owner download:
   a. Press Windows key + R, enter   steam://open/console   and press Enter. Steam opens with a Console page.
   b. In the box at the bottom, enter this and press Enter (122 MB):
          download_depot 214490 214502 636245117775294378
      Wait for "Depot download complete".
   c. Then this (22 GB):
          download_depot 214490 214503 3949263265395451999
      Wait for "Depot download complete" again. Nothing much is shown until then.
   They go to a folder of their own (steamapps\content\app_214490); your installed game is not touched. Once the app is on your headset you
   can delete that folder.


2. MAKE THE APP
   a. Extract the whole zip, to a folder with a short name on a drive with 5 GB free, such as C:\isolation.
   b. Connect the headset by USB.
   c. Double-click isolation.bat.
      If Windows says it protected your PC: More info, Run anyway. (It says so of programs few people have.)
   It finds the files and does the rest. If it is stopped, start it again: it goes on from where it was.


OPTIONS, from a command prompt in the folder
   isolation.bat --check                     only check the game's files
   isolation.bat --no-install                only make the app: work\isolation-first-level.apk
   isolation.bat --install-only              install the app made before
   isolation.bat --game D:\a --game D:\b     where the files are, if they are not in Steam's folders
   isolation.bat --work D:\isolation         make everything there
   isolation.bat --jobs 4                    compile fewer files at once (if the PC runs out of memory)
   isolation.bat --help                      all of them


IF SOMETHING GOES WRONG
   "Not found", though both downloads are done    Give the two folders that Steam's console named, with --game for each.
   "Not as Steam has them"                        A download is not complete: enter its download_depot line again.
   It keeps waiting for the headset               Put it on and allow this PC. Another cable or USB port often helps: some only charge.
   Your antivirus holds something back            It compiles thousands of files; allow the folder and start again.
