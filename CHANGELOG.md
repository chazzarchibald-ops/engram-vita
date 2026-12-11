# Changelog

## 2.1

### Fixed

- **Place fonts in the wrong places with a Live Area font too big to use.** The home screen fell back to the system font, but without the setup the system font gets when only place fonts are set, so Paf reopened fonts as it went and the place fonts came out where they weren't set.
- **With the kernel plugin loaded, the Vita could reboot once asleep** ("a problem occurred the last time this system was used"), at once or a few minutes in, even with Engram itself off. The kernel plugin's thread looked at a file every 2 seconds whether the Vita was asleep or not, and could turn the screen on from its timer. Now it does nothing at all from the system's suspend till it's back, and it no longer looks for the keyboard file on a timer: only when Engram makes or removes it.
- **The Vita turned itself off a while after the screen went off** (with Engram Music Player and Keep Playing When Screen Off on). With a song paused, the kernel plugin kept the screen off in place of the sleep for up to 30 minutes, then asked for the sleep from its own thread, which didn't put the Vita to sleep: it stayed awake in the dark till the battery ran flat, and the next start said the system hadn't powered off correctly. Now only music that's playing keeps the screen off (paused, the Vita sleeps straight away, as the 2.0 notes said), and when the music stops, Engram asks for the sleep from SceShell, the way the power button does. If the Vita still isn't asleep 15 seconds later, the screen comes back on rather than leave it awake in the dark.
- **The kernel plugin's hooks are in only while music plays.** Engram reads SceShell's own play state (firmwares 3.60 and 3.65: the same code in both, its data 0x520 bytes lower on 3.60, found by matching 3.65's code in a 3.60 dump), from any screen and with the screen off, and tells the kernel plugin, which puts its audio, power button and screen hooks in as a song starts and takes them out 3 seconds after it's paused or stopped. With no music playing, the Vita suspends and sleeps just as it would without Engram. The keyboard's hook goes in only with a keyboard font set. With an Engram that can't read it (2.0's), the hooks are in only while the lock screen's read says the music plays: kept in through every sleep, as 2.0 did, a 3.60 Vita rebooted out of a sleep with a song paused.
- **On 3.60 the Vita stayed awake with the screen off once the music was paused or had ended**, until the power button was pressed (44 to 125 seconds in testing). 3.60's power button never reaches the kernel plugin's suspend hook, so no hold began and nothing asked for the sleep when the music stopped. Now, on both firmwares, when a song's been paused or the music's stopped for 5 seconds with the screen off (and no hold), the kernel plugin asks Engram for the sleep, the way the power button does; if the Vita's still awake 15 seconds later, the screen comes back on. Tested on 3.60 and 3.65: the Vita slept each time and woke with the song still loaded.
- **The Vita could stay awake in the dark for hours after a sleep**, till its battery ran flat (firmwares other than 3.60 and 3.65; on those the Vita's left to sleep on its own, as it would without Engram). If the screen is off with a song loaded in the Music app (paused, or "playing" with nothing heard) and the Vita is still awake two minutes later, Engram asks for the sleep again, the way the power button does. Another plugin can keep the Vita from going back to sleep on its own, as vitacompanion's nosleep (a power lock, on at every boot) did here.
- **Engram kept drawing while the screen was off.** SceShell keeps running about 30 frames a second with the screen off, and Engram drew all the while: Fluid's smoke on three cores, the music player and its covers, Color Flow, Music Pulse, the visualizer, the Loading Animations' search and the home page's work. Now they all rest while the screen is off, music held on or not (Fluid lets go of its memory), and come back as the screen turns on. Needs `engram_kernel.skprx`, which tells Engram the screen's off: from its screen hook while music plays, and from the screen's brightness (0 when it's off) the rest of the time.
- **The lock screen showed the Live Area's font for seconds before its own**, on every wake. Engram heard the screen was back only when its music thread next read the music service, which waits for the console to finish waking (6 s in a test); it now asks the kernel plugin each frame while the screen's off. The place fonts are also opened at boot, and the lock screen's Fluid waits for its font, so the first lock screen after a boot has its font at once too.

### Changed

- **Fonts trimmed for the home screen.** The installer makes a copy of each font with only its Latin letters, in `fonts/latin`, and the Live Area, lock screen, status bar, boot warning and quick menu read it: Poppins 157 to 17 KB, Pacifico 322 to 47 KB, Press Start 2P 115 to 42 KB. It trims fonts as it downloads them and as it starts. Letters a copy doesn't have show in the system font there; apps and the keyboard keep the whole font. TrueType fonts only. The Settings lists show the trimmed size.
- **Home screen fonts take less of SceShell's memory**, which running out of crashes it:
  - The Live Area font and each place font can be 512 KB at most (1 MB before), and the fonts SceShell keeps in its memory 96 KB together (a 115 KB Live Area font in memory still left SceShell's biggest free block at 80 KB; from its file, 240 KB). A Live Area font over 96 KB is no longer read into memory (with a 321 KB one, SceShell hadn't the memory left for the wave and the bubbles' glass): Paf opens it from its file, in its Latin font slot. A font past that isn't used, and the system font shows.
  - The boot warning's font can be up to 512 KB: it's read into memory for the seconds the warning shows, and freed once the warning's gone: Paf's own font goes back in its place.
  - The biggest of the Live Area, lock screen, status bar and quick menu fonts is always opened from its file (which SceShell holds open), so it takes none of SceShell's memory, and the others are read in while they fit in 96 KB; only one font is opened from its file, shared by the others on the same font. A font that doesn't fit isn't used, and the system font shows. With three held open, SceShell's FTP server stopped taking connections, and SceShell crashed minutes later with its memory blocks run out.
  - A big place font whose file doesn't open is left out, rather than read into SceShell's memory.
  - The font lists show each font's size, and mark fonts "too big" or "big: one place" where they apply. The keyboard's and the apps' lists show the size alone: the keyboard takes fonts up to 8 MB, and apps up to 12 MB.
  - About Fonts in Settings explains the limits.
- **System Font on a place is the system's font**, even with a Live Area font set: the Live Area font is for the Live Area, and the lock screen, status bar, boot warning and quick menu follow it only on Same as Live Area. Before, System Font there showed the Live Area font. The system's font comes from the system's shared memory, so it takes none of SceShell's.
- Each line of Engram's log starts with the time since the Vita started, in ms, on the kernel plugin's log's clock, so the two logs line up.
- Grid Size's description says the home screen's fonts share Fluid's memory: with several custom fonts loaded and memory tight, the smoke may come out a size smaller.
- The logs list the plugins loaded at boot, with the memory each one's code and data take: Engram's log the home screen's (SceShell's), the kernel plugin's log the kernel's. It helps tell what else is taking the home screen's memory when it runs out.
- The kernel plugin keeps the last boot's log as `ur0:data/engram/kernel_log.old.txt`, so a log of what happened before a crash or a flat battery is still there.
- The kernel plugin's log says when the screen goes off and on, each sleep and wake with the time and battery level (one line for the suspend and one for the resume), and how long the Vita has been awake with the screen off.
- With the screen off, the health line in the log is written once a minute rather than every 15 seconds.

## 2.0

2.0 adds two new categories, **Lock Screen** and **Quick Menu**, a **System** category with **Loading Animations**, and a kernel plugin, `engram_kernel.skprx`, that some of them need. It's officially supported on retail **3.60** as well as 3.65.

### New

- **Engram Music Player** (Lock Screen > Engram Music Player): while the Music app plays, the lock screen shows a coverflow of your songs' covers on the left, with the clock and date moved to the right. Swipe the covers to change song, use the play, previous and next buttons, or drag the bar to seek. **Show When Paused** keeps it there while the music is paused.
  - **Keep Playing When Screen Off:** the power button turns the screen off instead of putting the Vita to sleep while music plays, so the music goes on; if the system stops it anyway, Engram plays it again where it stopped. Paused, the Vita sleeps as usual. Needs `engram_kernel.skprx`.
  - **Color Flow**, a recreation of ColorFlow for iOS: colours the player from the playing song's cover (Music Player Only), or the whole lock screen around it too (Everything), with a **Transparent Background** switch.
  - **Music Pulse:** the lock screen's card, the player's panel or both get an outline that glows with the beat, from the song's **Bass**, **Loudness** or **Frequency**. Needs `engram_kernel.skprx`.
  - **Cache Cover Images** keeps the covers in `ur0:data/engram/Coverflow` so they load at once, and **Clear Cover Cache** empties it.
- **Visualizer** (Lock Screen > Engram Music Player > Visualizer), a recreation of Mitsuha Forever for iOS: on the lock screen's background or in the music player's panel. Styles **Wave** (water that ripples with the music), **Bar**, **Line**, **Dot** and **Siri** (three coloured waves), with Hide When Silent, Number of Points, Bar Spacing, Bar Corner Radius, Line Thickness, Color (Dynamic from the cover, Siri, or one of 10 Custom colours), Opacity, Water Level, Gain and Siri Position.
- **Quick Menu** category: the playing song's **Cover Art** in the quick menu you open by holding the PS button, with **Color Flow** for the whole quick menu and a **Transparent Background**.
- **Loading Animations** (System > Loading Animations): eight animations in place of the system's ring of balls (Orbit, Comet, Bounce, Ripple, Atom, Equalizer, Flip and Grid), at three speeds. They play after the boot warning, while the home screen, LiveArea and notifications load, in "Please wait" boxes and in the system apps, which Engram adds itself to in taiHEN's `config.txt` while the switch is on. Videos, Party and near keep the system's.
- **Keyboard & Keypad** font (Fonts): the on-screen keyboard's and the number keypad's keys in a font of your own, on the home screen and in apps and games. Engram draws the English keyboard's letters, digits and marks in it when you pick it. Needs `engram_kernel.skprx`; `.pvf` fonts can't be used here.
- **engram_kernel.skprx**, Engram's kernel plugin: music with the screen off, the music covers, Music Pulse, React to Music and the Keyboard & Keypad font. Engram runs without it, without those. Its source is in `kernel/`.
- **Fan**, a new Scroll Animation: the page turns and swings out to the side like a fan's blade. It recreates EmotionUI, ViktorX11's effect for Cylinder on iOS (requested in issue #4).
- **Page Slide Up** and **Page Slide Down**, from Barrel: the pages are a deck of cards. Up slides the page you leave up off the deck, over the next one lying still underneath; Down slides the next page up onto the deck, over the one you were on. Going back runs them in reverse.
- **Fluid** (Lock Screen > Fluid), after Fluid Widget and SmokeBoard for iOS: colored smoke that swirls as you drag your finger behind the lock screen's clock. The lock screen still works under your finger. Grid Size goes from 48 x 27 to HD 320 x 180 (the HD sizes draw the colour finer over a 64 x 36 flow, worked out on cores 1, 2 and 0), with Colors (Rainbow, Ocean, Ember, Smoke), Changing Colors (the trail keeps its old colors as new ones come in, like SmokeBoard Pro), Idle Puffs, Fade and Frame Rate. It exists only while the lock screen shows, and rests while a game or app is running, so their cores and memory are left alone. Its memory is Engram's own blocks, with Paf's heap only while 512 KB of it stays free; a grid too big for the memory, or for the texture pools (the default, else the text cache), falls back one size at a time. The colour's step has no divisions and runs beside the flow's, so HD 384 x 216 takes about 19 ms a step. The Live Area's Fluid, in the test builds, was taken out. Fluid leaves SceShell 256 KB of memory blocks and 1 MB of Paf's heap, makes its threads before its memory, and gives its memory back the frame the lock screen goes, so the home screen keeps its wave and its bubbles' glass (HD 384 x 216 took them away in a test build). The 1 MB of Paf's heap is counted in 64 KB pieces, as after quitting Music the heap had no 1 MB piece and the smoke didn't come back. The colour takes 4 bytes a cell instead of 6, rounded at random so it still fades smoothly: The picture is drawn into the colour set the step has just finished with, not a buffer of its own: HD 384 x 216 needs about 740 KB instead of 1.4 MB, so it fits even after Music has been opened. The smoke now also shows when the lock screen comes up with music already playing: the visualizer's planes had hidden the clock from Engram's search. At boot, Fluid waits for the Live Area to finish loading before taking any memory, and the log notes what SceShell has spare along the way.
- **Credits** in Settings are a row for each credit (Engram, Scroll Animations, Motion Depth, Visualizer, Color Flow, Fluid, Special Thanks): the one row was cut off.
- **Download fonts**, in the installer: every font family on Google Fonts (about 1,960), browsed the way its website shows them. Search by name or designer on an on-screen keyboard; sort by popular, trending, newest or name; filter by category, language or what's on your Vita; and see each family's card in its own letters, with the sample of your choice. A family's page shows more of it and what it is, and downloads it into `ur0:data/engram/fonts`; Square twice deletes it again. The list is the one fonts.google.com loads, kept in `ux0:data/engram_installer` with the previews. The installer now also trusts GlobalSign Root CA, which Google's certificates chain to, and says when the fonts folder holds more than the 40 fonts Engram's Font settings list.
- **Retail firmware 3.60**, officially supported as well as 3.65, thanks to Alan Poulain (alanpoulain), who ported it and tested it on 3.60 (#5). Engram accepts 3.60's SceShell (NID `0x0552F692`). Place fonts also check that ScePaf is 3.60's (`0xCD679177`) or 3.65's (`0x73F90499`), not only its segment sizes: the two builds' segments are the same size, and every offset Engram reads in Paf is the same in both.
- **Fluid, React to Music** (Off, Bass, Loudness, Frequency): while music plays, a burst of color comes in on each hit, bigger and faster on the louder ones. The level is measured as Music Pulse measures it, against the song's own peak and average, so quiet songs react too. Idle Puffs wait while the music drives it. Needs `engram_kernel.skprx`.
- **Fluid, While a Game Runs:** keeps the lock screen's smoke going while a game or app is running. Off (the default), it rests as before.
- **View QR**, in the installer's My other projects: beside Open its page and Open release page, it shows the page's address as a QR code to scan with a phone's camera, as the Vita's own browser can't open GitHub. Any button or tap puts it away. The codes are made by Project Nayuki's QR Code generator library (MIT); its licence, and curl's and Mbed TLS's, are in the VPK's `licenses` folder.
- **The installer's Download fonts:** each card's sample is the font's name to start with. Changing Sort, Category, Language, Sample, Show or the search goes back to the top of the list. A rail down the left, 0-9 and A to Z, goes to the first font starting with the one tapped (sorting by name if the list wasn't); with the buttons, Left from the left column reaches it, Up and Down move through it with the cards following, L and R skip to the next letter that has fonts, and Right goes back to the cards.
- **The installer puts the kernel plugin in:** Install copies `engram_kernel.skprx` to `ur0:tai` and lists it under `*KERNEL`; Uninstall takes it out again. An install without it shows as one to update.
- **The installer's new look:** a new bubble (the coverflow card with glass bubbles going round it) and a new LiveArea page, with Engram's features fanned out like the Fan animation.

### Changed

- **Fonts is in System now**, under Loading Animations (Settings > System > Engram > System > Fonts). Its settings are the same.
- **The installer is 2.0**, the same version as Engram from now on.
- **Visualizer:** Water Level now defaults to 30% and Gain to 25%. Saved settings keep their values.
- **Tweaks Reborn:** My other projects in the installer shows Tweaks/Plugins by its new name, with its new bubble, and finds it at its new address, [vita-tweaks-reborn](https://github.com/chazzarchibald-ops/vita-tweaks-reborn).
- **A project's bubble comes from its newest release:** My other projects shows Tweaks Reborn with the `icon0.png` of the `tweaks_installer.vpk` in its newest release (pre-releases too), so a new icon shows without a new Engram Installer. It's fetched only when that VPK changes, checked against GitHub's SHA-256, and kept in `ux0:data/engram_installer/bubbles`; the copy built in stays as the fallback. CyberFlow's VPK (15 MB) is too big to fetch for this, so it keeps its built-in bubble. Ported from the Tweaks Reborn installer.

### Fixed

- **Fixed, Fluid on 3.60:** SceShell crashed on a 3.60 Vita seconds after the lock screen's smoke started. Paf's default texture pool has no room for the bigger HD sizes there, so the smoke's texture went to the pool Paf draws text from, leaving too little for the lock screen's clock and player. Grid Size's HD 384 x 216 is gone; a saved HD 384 x 216 becomes HD 320 x 180.
- **Fixed:** with no `engram_kernel.skprx` loaded, 2.0 crashed SceShell at boot (seen on a 3.60 Vita), until its failsafe turned it off. Engram now calls the kernel plugin only when taiHEN's `config.txt` lists it and the system has linked it.
- **Fixed:** after opening Engram's page, HENkaku Settings failed with C2-7976-9. Engram's Clear Cover Cache button had taken over the button handler of every Settings page, keeping only the last one's; it now only wraps the System page's, where its rows are.
- **Fixed, the lock screen's coverflow:** a swipe sometimes didn't change the song, or went back two. Engram sent play 150 ms after a next or previous, and a second previous 300 ms after the first, which on a 3.60 Vita came before the Music app had changed song. It now waits for the song to change (up to 2 s), sends the second previous only when the song started over, and plays only if it isn't playing. The covers either side now follow the songs the Music app was seen to play after each other, where Engram's guessed order (by title) was wrong, and the cards take the new song as soon as it changes instead of waiting for the one guessed.
- **Fixed, the coverflow's song order:** songs whose titles start with a number were put first, but the Music app lists them after the ones starting with a letter, so a cover showed before the first song with nothing to play there. Engram now sorts letters before digits, as the Music app does.
- **Fixed, the installer and GitHub:** Check for a new version, and a project's releases, photos and downloads, failed ("Couldn't check that api.github.com is who it says", 0x80435061). GitHub stopped taking the ciphers the Vita's own HTTPS library offers, so its handshake failed. The installer now does its own HTTPS with curl on mbedTLS (TLS 1.2 and 1.3), trusting only the authorities it carries: GitHub's (USERTrust RSA and ECC, Sectigo Root R46 and E46 with DV R36 and E36, so either of its certificates checks out), Let's Encrypt's (ISRG Root X1 and X2, and Root YR with YR1 to YR3, which GitHub's `raw.githubusercontent.com` and release files moved to) and Google's (GlobalSign, GTS Root R1 to R4). Every host it talks to was checked against that list. When a project's photos can't be had, the frame says why, and every network failure is written to `ux0:data/engram_installer/net_log.txt`. The Vita's own browser can't be fixed this way, so Open page still fails on GitHub.
- Two of Engram's threads writing to the log at once no longer write over each other's lines, and the log says whether the kernel plugin is used.
- The kernel plugin's log is now `kernel_log.txt` (the test builds' `kernel_probe.txt` is deleted), and like Engram's own it's written only while the Logging switch is on. The test builds' heartbeat line every 30 seconds is gone.

## 1.6

### New

- **Engram Installer** (`engram_installer.vpk`): an app that installs, updates and uninstalls Engram for you. Install copies `engram.suprx` to `ur0:tai` and adds Engram's lines under `*main`, `*NPXS10015` and `*NPXS10016` in the `config.txt` taiHEN uses, keeping the old file beside it as `config.txt.engram-installer-old`. It can also add Poppins and Righteous, the two fonts its own text is in, to Engram's fonts folder. **Check for a new version** asks GitHub for the latest release, and when there's a newer one, downloads its installer, checks it against the SHA-256 GitHub lists and has the Vita install it over the one running. That goes through a small updater app (an Engram Updater bubble that the new installer deletes again), as an app can't replace its own files.

- **My other projects**, in the installer: the author's other plugins and apps for the Vita, Tweaks/Plugins and CyberFlow Launcher, each with photos and what it does. **Download** lists a project's releases with their notes, and installs the newest one; an older release can be read about and opened on GitHub. Both go in through the Vita's own installer: CyberFlow with a switch for its data files (422 MB), which are unpacked to `ux0:data/RetroFlow`, and Tweaks/Plugins as its own installer app, which then puts the plugin in and keeps it up to date. Everything downloaded is checked against the SHA-256 GitHub lists for it. The photos, releases and notes are kept in `ux0:data/engram_installer`, so they show at once the next time, and with no network.
- The installer's enter and back buttons are the Vita's own: O and X on a Japanese console, X and O elsewhere, or as HENkaku Settings has them.
- The installer says when the Engram installed isn't the one it carries, so an update isn't missed.
- The installer has a version of its own, 1.0, beside Engram's, and its main page says who Engram is by.
- **Install or update Engram** could leave the old plugin in place on a Vita that wouldn't let the file be renamed over or removed. It now writes over the file where it is when that happens, and a copy that still fails shows the system's error code and puts the old plugin back.

### Improved

- **Fonts > Apps sets itself up:** giving an app a font adds Engram's line under that app in taiHEN's `config.txt`, and setting it back to System Font takes it out. Engram keeps a copy from before each change (`config.txt.engram-old`) and the original (`ur0:data/engram/tai_config_original.txt`).
- **Place fonts with the Live Area on System Font:** the lock screen, status bar, boot warning and quick menu can have fonts of their own while the rest of the home screen keeps the system font. In this setup Chinese text on the home screen uses the Japanese font's kanji, and Korean letters show as blanks.
- Place fonts go in once a boot, and places on the same font share one copy of it. Fonts up to 128 KB are read into the home screen's memory; bigger ones are opened from their files instead, which saves memory but holds the file open.
- The Settings page can show under `*NPXS10016` too, the title ID Settings has when the system or another app opens it.
- A **Logging** switch in Settings.

### Changed

- An app with no font chosen keeps the system font. Choose Same as Live Area for it to follow the Live Area font, as it did in 1.5 by default.

### Fixed

- With a Live Area font set, Photos, Music and Camera wouldn't start (#3). The home screen no longer opened the system's shared fonts, which those apps rely on; Engram now opens them.
- After a quarter of an hour or so, place fonts could stop changing and the log grew by megabytes: each new font object left a system font open until Paf's font library was full.
- With the Live Area on System Font, a place's font could come out blank.
- A place whose font couldn't be opened showed one of the system's decorative fonts (the quick menu in a script font). It now keeps the Live Area font, or the system font.

## 1.5

The second public release.

### New

- **Fonts**, a new category. Put `.ttf`, `.otf` or `.pvf` fonts in `ur0:data/engram/fonts` and choose:
  - **Live Area**: the whole home screen's font, the Live Area and its app pages included.
  - **Lock Screen**, **Status Bar & Notifications**, **Boot Warning** and **Quick Menu**: a font of their own each, or Same as Live Area. Letters a place's font doesn't have come from the Live Area font. The quick menu's buttons and toggles are covered, and so are Quick Menu Plus's Restart and Power Off and VitaTweaks' CustomWarning text.
  - **Apps**: a font for each of 17 system apps, once Engram's line is under the app in `config.txt`.
  - Fonts over 1 MB are marked "(too big)" and left out on the home screen, which has little memory to spare. Apps take bigger fonts.
- **Icon Placement** (Live Area): Open Book, Sphere and Inverted Sphere layouts for the home screen's icons, with Strength, and their own layout for open folders.
- **App Page Animation** (Live Area): the scroll animations for the apps' LiveArea pages as you swipe between them: Cube (Inside), Spin, Shrink or Random, with Fade Out, Fade In and Intensity.
- **The Engram switch**, at the top of the Engram page: on while Engram is running, off after the failsafe has turned it off. Turn it on to try again, or off to stop Engram.

### Improved

- Engram rests while an app is open: Motion Depth stops reading the motion sensor and nothing else runs, to save battery.
- The failsafe turns Engram off only after two boots in a row that crashed within 30 seconds, so a quick restart doesn't trip it.
- The log starts again past 256 KB, keeping the previous one as `log.old.txt`.

### Fixed

- Motion Depth didn't respond on Vitas where nothing else had started the motion sensor: its deadband swallowed slow turns. It now works with or without reVitaMotion (#1).
- Icons could be left tilted at the wrong angles after opening and closing folders with Icon Placement and scroll effects on.
- Other plugins' Settings entries (Turbo Storage's) could disappear next to Engram's. Engram now adds its rows after theirs when listed straight after `henkaku.suprx`, and a smaller page otherwise.
- Long descriptions in Settings were cut off after 255 characters.
- Possibly fixed: the Settings app not responding to touch after using App Page Animation.
- The README has a Troubleshooting section, including what to do when Engram's Settings page is missing (#2).

### Shelved

- A second try at Wallpaper Parallax, with Shadows.

## 1.0

The first public release: Live Area with Scroll Animations (a port of Cylinder for iOS, 15 effects) and Motion Depth (inspired by ShadowBoard for iOS).
