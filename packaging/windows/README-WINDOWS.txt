Grabba for Windows
==================

Grabba saves a YouTube link as a file. The default is the best audio stream,
decoded to WAV for a DAW; FLAC and video at several resolutions are one
choice away. Downloads land in the Samples folder of your user folder
(%USERPROFILE%\Samples) unless you pick another folder with Change....

This folder is portable: keep grabba.exe together with the Qt DLLs that came
with it, and run it from anywhere. Nothing is installed.


Requirements
------------

Grabba needs two programs on PATH:

  yt-dlp  - resolves and downloads the video and audio streams
  ffmpeg  - decodes the audio and merges the video streams

Install them with winget in a terminal (PowerShell is fine):

  winget install yt-dlp.yt-dlp
  winget install Gyan.FFmpeg

Then close the terminal and open a new one, so both are on PATH. If Grabba
reports that one is missing, that is the step to repeat.


How to run
----------

Double-click grabba.exe to open the window. Paste a link, name the file,
choose a format, and download.

From a terminal you can do the same without the window:

  grabba.exe <url>                  Audio - WAV (the default)
  grabba.exe <url> --flac           Audio - FLAC
  grabba.exe <url> --video 720      Video - 720p
  grabba.exe <url> --json           print {"path":...,"title":...,"name":...,"format":...}
  grabba.exe --help                 the full option list


The first run
-------------

grabba.exe is not code-signed, so Windows SmartScreen warns the first time
you run it. Choose More info, then Run anyway. This does not happen again
for that copy of the file.


Where files go
--------------

Downloads land in the Samples folder of your user folder. Use Change... next
to "Saving to" to pick another folder; Grabba remembers the choice in
%APPDATA%\grabba. Grabba never overwrites an existing file: if the name is
already taken, it stops with a message instead.
