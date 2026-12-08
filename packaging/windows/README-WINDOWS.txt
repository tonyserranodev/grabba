Grabba for Windows
==================

Grabba saves a YouTube link as a file. The default is the best audio stream,
decoded to WAV for a DAW; FLAC and video at several resolutions are one
choice away. Downloads land in the Samples folder of your user folder
(%USERPROFILE%\Samples) unless you pick another folder with Change....


Installed copy
--------------

If you ran Grabba-Setup, everything Grabba needs is already installed:
yt-dlp, ffmpeg, and ffprobe live in the same folder as grabba.exe. There is
nothing else to install or configure. Launch Grabba from the Start Menu.


Portable copy
-------------

The portable folder works the same way: keep grabba.exe together with the
Qt DLLs and the bundled yt-dlp.exe, ffmpeg.exe, and ffprobe.exe, and run it
from anywhere. Nothing is installed; deleting the folder removes it.


Updating yt-dlp
---------------

YouTube changes often. When a download starts failing, press Update yt-dlp
in the window; it updates the bundled yt-dlp in place and reports what it
did. ffmpeg is bundled and rarely needs updating.


Where files go
--------------

Downloads land in the Samples folder of your user folder. Use Change... next
to "Saving to" to pick another folder; Grabba remembers the choice in
%APPDATA%\grabba. Grabba never overwrites an existing file: if the name is
already taken, it stops with a message instead.


The first run
-------------

grabba.exe is not code-signed, so Windows SmartScreen warns the first time
you run the installer or the portable exe. Choose More info, then Run
anyway. This does not happen again for that copy.


Command line
------------

From PowerShell or cmd you can use the same program without the window:

  grabba.exe <url>                  Audio - WAV (the default)
  grabba.exe <url> --flac           Audio - FLAC
  grabba.exe <url> --video 720      Video - 720p
  grabba.exe <url> --json           print {"path":...,"title":...,"name":...,"format":...}
  grabba.exe --help                 the full option list

Redirecting works too:

  grabba.exe <url> --json > out.json


Uninstalling
------------

Use Apps & Features. Your Samples folder and the remembered settings in
%APPDATA%\grabba are kept.


Licences
--------

See licenses\README.txt. Grabba is MIT, Qt is LGPLv3, yt-dlp is Unlicense,
and ffmpeg is GPLv3 with the source offer in licenses\ffmpeg\.
