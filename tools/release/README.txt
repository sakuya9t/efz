efz @VERSION@ (@PLATFORM@)
https://github.com/sakuya9t/efz

Eternal Fighter ZERO 4.02 as a native 64-bit game, with EfzRevival 1.02h's rollback
netplay and practice tools built in, and trained agents that play inside the game.

This is the program only. It holds none of the original game's files: it needs the data
of a legitimately obtained EFZ 4.02 install (the folder with its "system" folder).


STARTING IT

Copy what this archive holds into the EFZ folder and start the game from there, or
start it from anywhere and name the folder:

  Windows   efz.exe --data C:\path\to\EFZ
            Keep the DLLs and .pdb files beside efz.exe (the C++ runtime, and the
            names a crash report gives). The programs aren't signed: if Windows
            says it protected the PC, choose More info, then Run anyway.

  macOS     efz.app/Contents/MacOS/efz --data /path/to/EFZ
            The apps aren't signed by a registered developer, so macOS won't open
            them as downloaded. In Terminal, in the folder that holds them:
              xattr -dr com.apple.quarantine efz.app efz-convert.app
            Then efz.app in the EFZ folder finds the data on its own. (System
            Settings, Privacy & Security, Open Anyway also opens it, but macOS
            may run it from a copy elsewhere, where it finds no data.)
            Needs macOS 11 or later.

  Linux     ./efz --data /path/to/EFZ
            Needs glibc 2.38 or later (Ubuntu 24.04, Debian 13, Fedora 39 or
            newer) and an X11 or Wayland desktop.

Without --data the game looks in $EFZ_DATA, the current folder and its own folder.
It writes key.ini, records, replays, screenshots and logs to the EFZ folder, or to the
user's preferences folder when that can't be written (--save DIR chooses another).
Alt+Enter or F11 toggles full screen.


WHAT ELSE IS HERE

- efz-convert (efz-convert.exe, efz-convert.app): the replay tool. Records and
  replays dropped on its window convert both ways, or into videos.
- THIRD-PARTY.md: the libraries built into both programs, and their licences.


AGENTS

Agent files (.efzagent) are at https://huggingface.co/sakuya9t/efz. Put one in a
folder named "agents" in the EFZ folder; on VS HUMAN's character select, F5 and F6
switch who plays P1 and P2. The "cpu" files go in agents/cpu, for OPTIONS' CPU
COMBO.


MORE

The documentation is in the repository's docs folder: native.md (the game),
netplay.md (NET PLAY), revival-features.md (practice and more), agents.md,
logging.md (logs, records, the replay tool).
