ISOLATION: FIRST LEVEL
A Quest 3 app of Alien: Isolation's first level, made on your PC from your own copy of the game.

This is an unofficial fan project, not made or endorsed by SEGA, Creative Assembly, Feral Interactive, Valve or Meta. None of the game
is in this download: you need to own it on Steam.


WHAT IT DOES
  1. Finds the game's Linux version on your PC and checks its files. (Windows too: Steam gives it to every owner.)
  2. Recompiles the game's program for the headset, on your PC.
  3. Packs that and the first level's files into an app, and installs it on your headset.

You get the opening films, the main menu and the first level, in VR. When the game goes on to the second level, the app closes.


WHAT YOU NEED
  - Alien: Isolation on Steam
  - A Quest 3 or 3S (tried on a Quest 3) with developer mode on, about 7 GB free, and a USB cable
  - A 64-bit PC with Windows 10 or 11, or Linux; 8 GB of memory or more
  - About 5 GB free for making the app, and 22 GB more if the game's Linux version has to be downloaded
  - Internet: it fetches a compiler from Google (about 85 MB) and, if you have none, adb (about 10 MB)

It took about 5 minutes on a 6-core Ryzen 5 5600X; fewer cores take longer.


HOW TO START
  Windows: see README-WINDOWS.txt
  Linux:   see README-LINUX.txt


DEVELOPER MODE ON THE HEADSET
  Meta only lets a headset take apps from a PC in developer mode:
  1. Sign in at developers.meta.com with your Meta account and create an organization (any name; it is free).
  2. In the Meta Horizon phone app: your headset, Headset settings, Developer mode: on.
  3. Connect the headset by USB, put it on, and choose Allow when it asks about this computer.


PLAYING
  The app is in the headset's library under Unknown Sources: "Isolation: first level".
  Its first start takes a little longer, while it unpacks the game: the view is empty for some 15 seconds.
  Turning is by steps of 30 degrees.


KNOWN LIMITS
  - It is a test version: expect rough edges.
  - Extra content (DLC) is not in it. Choosing it in the menu may close the app.
  - Speech is in English.


GOOD TO KNOW
  - The app it makes has your copy of the game in it. It is for your own headset: please don't pass it on.
  - Your game's files are only read, never changed. Mods have to be taken out first.
  - It never asks you to sign in to anything, and sends nothing anywhere.
  - Everything it makes is in the "work" folder beside it. You can delete that when you are done, but then a newer version of the app will
    not install over this one: the key that signs it is in there (signing-key.json).
  - To remove it all: uninstall the app in the headset and delete this folder.

This program is open source under the MIT License. Its licence and those of the parts it uses are in the LICENSES folder.
Source code: https://github.com/rhythmerc/standalone-isolation
