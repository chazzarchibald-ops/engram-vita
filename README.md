# Engram

![A PS Vita home screen on a custom theme, its icons laid out in 3D by Engram's Icon Placement](screenshots/home-screen.png)

Engram is a set of tweaks for the PS Vita's home screen, lock screen and quick menu, set in **Settings → System → Engram** (or in **Settings → Tweaks Reborn** with [Tweaks Reborn](https://github.com/chazzarchibald-ops/vita-tweaks-reborn)). Its settings are grouped by category: **Live Area**, **Lock Screen**, **Quick Menu** and **System**, which holds **Loading Animations** and **Fonts**. It runs on retail firmware **3.60** and **3.65** with taiHEN (HENkaku Ensō).

**Live Area** has four tweaks:

- **Scroll Animations**, a faithful port of [Cylinder](https://github.com/rweichler/cylinder) for iOS. The icons move as you scroll between pages. Effects can be combined, or picked at random for each scroll.
- **Motion Depth**, inspired by ShadowBoard for iOS. Tilt the Vita and the icons float above the wallpaper in 3D.
- **Icon Placement**, 3D layouts for the icons in place of the Vita's grid: an open book, a sphere like the Apple Watch's app grid, or the inside of a sphere.
- **App Page Animation**, the scroll animations for the apps' LiveArea pages, as you swipe left and right between them.

**Lock Screen** has:

- **Engram Music Player**, a coverflow of your songs' covers on the lock screen while the Music app plays: swipe to change song, with play, previous and next buttons and a seek bar. It keeps playing with the screen off, colours itself (or the whole lock screen) from the cover like ColorFlow for iOS, and can glow with the beat (Music Pulse).
- **Visualizer**, a recreation of Mitsuha Forever for iOS: Wave, Bar, Line, Dot or Siri, on the lock screen's background or in the player.
- **Fluid**, coloured smoke that swirls behind the clock as you drag your finger, like Fluid Widget and SmokeBoard for iOS, and can react to the music.

**Quick Menu** puts the playing song's cover in the quick menu, and can colour the quick menu from it.

**System** has **Loading Animations**, eight animations in place of the system's ring of balls, at boot, in LiveArea, in "Please wait" boxes and in the system apps, and **Fonts**, which changes the system's font with fonts of your own: one for the whole Live Area, separate ones for the lock screen, the status bar and notifications, the boot warning, the quick menu and the on-screen keyboard's keys if you like, and one for each of 17 system apps.

Some of these need Engram's kernel plugin, `engram_kernel.skprx`: music with the screen off, the covers, Music Pulse, Fluid's React to Music and the keyboard's font. The installer puts it in with Engram.

| App Page Animation | Icon Placement in a folder |
|---|---|
| ![Swiping from the home screen to Engram Installer's page, the two turning like the sides of a cube](screenshots/app-page-animation.png) | ![An open folder, Extras, with its icons laid out on a sphere](screenshots/folder-sphere.png) |

```text
Settings > System > Engram
  Engram                switch: on unless the failsafe (or you) turned Engram off
  Logging               switch
  Live Area
    Scroll Animations   switch, Effects, Randomize, Fade Out, Intensity, 3D Icon Tilt
    Motion Depth        switch, Style, Strength
    Icon Placement      Layout, Strength, Folders, Folder Layout, Folder Strength
    App Page Animation  switch, Effect, Fade Out, Fade In, Intensity
  Lock Screen
    Engram Music Player Coverflow Music Player, Show When Paused, Keep Playing When Screen Off,
                        Color Flow, Transparent Background, Music Pulse, Pulse Source,
                        Cache Cover Images
      Visualizer        Visualizer, Hide When Silent, Style, Siri Position, Number of Points,
                        Bar Spacing, Bar Corner Radius, Line Thickness, Color, Custom Color,
                        Opacity, Water Level, Gain
      Clear Cover Cache
    Fluid               switch, Grid Size, Colors, Changing Colors, Idle Puffs, Fade, Frame Rate,
                        React to Music, While a Game Runs
  Quick Menu            Cover Art, Color Flow, Transparent Background
  System
    Loading Animations  switch, Animation, Speed
    Fonts
      Live Area, Lock Screen, Status Bar & Notifications, Boot Warning, Quick Menu, Keyboard & Keypad
      Apps              a font for each of 17 system apps
      About Fonts
  Credits
```

## Screenshots

These are from 2.0 on a 3.65 Vita, with Engram's settings in Righteous, a font set with Engram's own **Fonts**.

### Lock screen

| Engram Music Player | Fluid |
|---|---|
| ![The lock screen while the Music app plays: a coverflow of covers on the left with City of Tears in front, the song's title, a seek bar and previous, pause and next buttons, the clock on the right, everything coloured purple from the cover, and a coloured wave along the bottom](screenshots/music-player.png) | ![The lock screen with rainbow smoke swirling behind the date and clock, over a theme's PlayStation logo](screenshots/fluid.jpg) |
| **Engram Music Player** while the Music app plays. The songs' covers are in a coverflow on the left: swipe it to change song, or use the previous, pause and next buttons and the seek bar under the title. The clock and date move to the right. Color Flow is on **Everything**, so the whole lock screen takes its colours from the cover, and the **Visualizer**'s Wave runs along the bottom with the music. | **Fluid** at HD 320 x 180 in Rainbow: smoke swirls behind the clock wherever you drag your finger, and Idle Puffs keep it moving when you don't. The lock screen still works as usual under your finger. The PlayStation logo and scanlines are the theme's own wallpaper. |

### Quick menu and loading animations

| Quick Menu | Loading Animations |
|---|---|
| ![The quick menu coloured purple, with the playing song's cover beside its title and previous, pause and next buttons under the Music slider](screenshots/quick-menu.png) | ![The Trophies app loading, with a small comet circling in the top right corner](screenshots/loading-animation.png) |
| The **quick menu** with Cover Art, Color Flow and Transparent Background on: the playing song's cover is beside its title, the whole menu is coloured from the cover, and the home screen shows through behind it. | **Loading Animations** work system-wide. Here Trophies is loading, and the **Comet** animation in the top right corner takes the place of the system's ring of balls. The same goes for boot, the LiveArea, "Please wait" boxes and the other system apps. |

### Engram's settings

| Lock Screen | Engram Music Player |
|---|---|
| ![The Lock Screen category: Engram Music Player and Fluid](screenshots/settings-lock-screen.png) | ![The Engram Music Player page: Coverflow Music Player, Show When Paused, Keep Playing When Screen Off, Color Flow on Everything, Transparent Background and Music Pulse on Both](screenshots/settings-music-player.png) |
| The **Lock Screen** category, with a page each for the Engram Music Player and Fluid. | **Engram Music Player:** the coverflow, Show When Paused, Keep Playing When Screen Off (the power button turns the screen off instead of sleeping while music plays), Color Flow (Off, Music Player Only or Everything), Transparent Background and Music Pulse, with more below. |

| Visualizer | Fluid |
|---|---|
| ![The Visualizer page: Visualizer on Lock Screen Background, Hide When Silent, Style Wave, Siri Position Middle, Number of Points 6 and Bar Spacing](screenshots/settings-visualizer.png) | ![The Fluid page: Fluid on, Grid Size HD 320 x 180, Colors Rainbow, Changing Colors, Idle Puffs and Fade Short](screenshots/settings-fluid.png) |
| **Visualizer**, in the music player's settings: where it shows (here the lock screen's background), Hide When Silent, the Style (Wave, Bar, Line, Dot or Siri) and each style's own settings, with Color, Opacity, Water Level and Gain below. | **Fluid:** the switch, Grid Size (48 x 27 up to HD 320 x 180), Colors (Rainbow, Ocean, Ember or Smoke), Changing Colors, Idle Puffs and Fade, with Frame Rate, React to Music and While a Game Runs below. |

| Quick Menu | System |
|---|---|
| ![The Quick Menu category: Cover Art, Color Flow and Transparent Background, all on](screenshots/settings-quick-menu.png) | ![The System category: Loading Animations and Fonts](screenshots/settings-system.png) |
| The **Quick Menu** category: Cover Art, Color Flow and Transparent Background. | The **System** category, with Loading Animations and Fonts. |

| Loading Animations | |
|---|---|
| ![The Loading Animations page: Loading Animations on, Animation Comet and Speed Normal](screenshots/settings-loading-animations.png) | **Loading Animations:** the switch, the Animation (Orbit, Comet, Bounce, Ripple, Atom, Equalizer, Flip or Grid) and its Speed. |

## What's new in 2.1

- **Sleep fixes with the kernel plugin:** its hooks are in only while music plays (Engram reads the home screen's own play state, on 3.60 and 3.65), so with no music the Vita suspends and sleeps as it would without Engram. Paused music no longer keeps the screen off, the Vita sleeps 5 seconds after the music stops with the screen off, and it no longer stays awake in the dark till its battery runs flat.
- **Engram rests while the screen is off**, music or not: Fluid, the player, Color Flow, Music Pulse, the visualizer and Loading Animations.
- **Home screen fonts are trimmed** to their Latin letters by the installer, and take at most 96 KB of SceShell's memory together; the biggest is opened from its file.
- The lock screen has its own font at once on every wake.

The full list is in the [changelog](CHANGELOG.md).

## What's new in 2.0

Everything since 1.6:

**New**

- **Engram Music Player** on the lock screen: a coverflow of your songs while the Music app plays. Swipe the covers to change song, or use the play, previous and next buttons and the seek bar. Show When Paused, Keep Playing When Screen Off (the power button turns the screen off instead of sleeping while music plays), Color Flow (the player, or the whole lock screen, coloured from the cover, like ColorFlow for iOS) with a Transparent Background, Music Pulse (an outline that glows with the bass, loudness or frequency), and a cover cache.
- **Visualizer**, a recreation of Mitsuha Forever for iOS: Wave, Bar, Line, Dot or Siri, behind the lock screen or in the player, coloured from the cover, Siri's colours or one of your choice.
- **Fluid**: smoke behind the lock screen's clock that swirls as you drag your finger, like Fluid Widget and SmokeBoard for iOS, up to HD 320 x 180, in Rainbow, Ocean, Ember or Smoke. It can burst with the beat of the music (React to Music) and keep going while a game runs. See [Fluid](#fluid).
- **Quick Menu:** the playing song's cover in the quick menu, and Color Flow for the whole quick menu.
- **Loading Animations:** Orbit, Comet, Bounce, Ripple, Atom, Equalizer, Flip or Grid in place of the system's loading ring, at boot, in LiveArea, in "Please wait" boxes and in the system apps.
- **Keyboard & Keypad font:** the on-screen keyboard's and the number keypad's keys in a font of your own, everywhere.
- **Fan**, **Page Slide Up** and **Page Slide Down**, three new Scroll Animations, from Cylinder's EmotionUI and from Barrel for iOS.
- **Engram's kernel plugin**, `engram_kernel.skprx`, which the music features and the keyboard's font need. The installer puts it in under `*KERNEL`, and takes it out on Uninstall.
- **Officially supported on retail 3.60**, as well as 3.65, thanks to Alan Poulain ([#5](https://github.com/chazzarchibald-ops/engram-vita/pull/5)).
- **Credits** in Settings have a row for each credit.
- **In the installer:** **Download fonts** (every family on Google Fonts, with search, sorting, filters and an A to Z rail), **View QR** in My other projects (a page's address as a QR code for your phone), a new bubble and LiveArea, and its version is now 2.0, the same as Engram's.

**Changed**

- The Visualizer's Water Level defaults to 30% and its Gain to 25%.
- My other projects shows Tweaks/Plugins by its new name, **Tweaks Reborn**, with its new bubble.

**Fixes**

- **The installer couldn't reach GitHub** ("Couldn't check that api.github.com is who it says"): GitHub stopped taking the ciphers the Vita's own HTTPS offers. The installer now does its own HTTPS with curl on Mbed TLS, so Check for a new version, My other projects and Download fonts work again.
- **Without `engram_kernel.skprx`, 2.0's test builds crashed SceShell at boot** (seen on 3.60). Engram now calls the kernel plugin only when it's loaded.
- **HENkaku Settings failed with C2-7976-9** after opening Engram's page.
- **The lock screen's coverflow** sometimes didn't change song on a swipe, or went back two, and put songs starting with a digit in the wrong place.
- Two threads writing to the log at once no longer mix their lines.

The [changelog](CHANGELOG.md) has the same list with more of the detail.

## What's new in 1.6

Everything since 1.5:

**New**

- **Engram Installer**, an app that installs, updates and uninstalls Engram for you, and updates itself from GitHub. See [Engram Installer](#engram-installer).
- **My other projects**, in the installer: the author's other plugins and apps for the Vita, with photos, each release's notes, and an Install button for the newest.
- **A Logging switch** in Settings.

**Improved**

- **Fonts > Apps sets itself up.** Giving an app a font adds Engram's line for that app to taiHEN's `config.txt`, and setting it back to System Font takes it out again. Engram keeps a copy of the config from before each change. See [Install](#install).
- **Place fonts with the Live Area on System Font.** The lock screen, status bar, boot warning and quick menu can have fonts of their own while the rest of the home screen keeps the system font. In that setup Chinese text on the home screen uses the Japanese font's kanji, and Korean letters show as blanks.
- **Place fonts use less memory.** They go in once a boot, and places on the same font share one copy of it. The biggest of the Live Area, lock screen, status bar and quick menu fonts is opened from its file instead of being read into the home screen's memory, and the others are read in while they fit in 96 KB together. A font that doesn't fit is left out, and its text shows the system font. The boot warning's font is read into memory for the seconds the warning shows, and freed once it's gone.
- **The Settings page shows under `*NPXS10016` too**, the title ID Settings has when the system or another app opens it.

**Changed**

- **An app with no font chosen keeps the system font.** Choose Same as Live Area for it to follow the Live Area font, as it did by default in 1.5.

**Fixes**

- **Photos, Music and Camera wouldn't start** with a Live Area font set ([#3](https://github.com/chazzarchibald-ops/engram-vita/issues/3)). The home screen no longer opened the system's shared fonts, which those apps rely on; Engram now opens them.
- **Place fonts could stop changing after a quarter of an hour or so**, while the log grew by megabytes. Each new font object left a system font open until the home screen's font library was full.
- **A place's font could come out blank** with the Live Area on System Font.
- **A place whose font couldn't be opened showed one of the system's decorative fonts**, such as the quick menu in a script font. It now keeps the Live Area font, or the system font.

The [changelog](CHANGELOG.md) has the same list with more of the detail.

## What's new in 1.5

1.5 is the second public release, after 1.0. Everything since 1.0:

**New**

- **Icon Placement** (Live Area): Open Book, Sphere and Inverted Sphere layouts for the home screen's icons, and for the icons in an open folder.
- **App Page Animation** (Live Area): the scroll animations for the apps' LiveArea pages as you swipe between them: Cube (Inside), Spin, Shrink or Random, with Fade Out, Fade In and Intensity.
- **Fonts**, a new category: your own fonts for the Live Area, the lock screen, the status bar and notifications, the boot warning, the quick menu, and 17 system apps. See [Fonts](#fonts).
- **The Engram switch**, at the top of the Engram page. It shows whether Engram is running, and turns it back on after the failsafe has turned it off. See [Safety and diagnostics](#safety-and-diagnostics).

**Improved**

- **Engram rests while an app is open.** With an app in front, Motion Depth stops reading the motion sensor and nothing else runs until you're back on the home screen, which saves battery.
- **The failsafe is less jumpy.** It now turns Engram off only after two boots in a row that crashed within 30 seconds, so a quick restart (to apply a font, say) no longer turns Engram off.
- **The log starts again** once it passes 256 KB, and the previous one is kept as `log.old.txt`, so a log you send is recent.

**Fixes**

Some of these may fix problems people saw on 1.0:

- **Motion Depth didn't respond to the Vita turning** on Vitas where nothing else had started the motion sensor, because the sensor's deadband swallowed slow turns. Engram now turns the deadband off while it reads the sensor, so Motion Depth works with or without reVitaMotion ([#1](https://github.com/chazzarchibald-ops/engram-vita/issues/1)).
- **Icons ended up tilted at the wrong angles** after opening and closing folders with Icon Placement and scroll effects on. Engram now works from where SceShell has each icon at the time, not where it was earlier.
- **Other plugins' Settings entries could disappear** next to Engram's (Turbo Storage's, for one). Engram now adds its rows after theirs when its line comes straight after `henkaku.suprx` (see [Install](#install)), and adds a smaller page otherwise, so Turbo Storage's still fits.
- **Long descriptions in Settings were cut off** after 255 characters.
- **Possibly fixed:** the Settings app not responding to touch after using App Page Animation, which may have been an app page left almost invisible in front. If you still see it, please open an issue.
- **A Troubleshooting section** for when Engram's page doesn't show up in Settings ([#2](https://github.com/chazzarchibald-ops/engram-vita/issues/2)).

**Shelved**

- A second try at Wallpaper Parallax didn't work out, and is shelved with Shadows (see below).

## Credits

- **Engram** by badmanwazzy37.
- **Cylinder** for iOS: Reed Weichler ([rweichler](https://github.com/rweichler/cylinder)), and **Barrel** for iOS by Aaron Ash, which Page Slide Up and Down come from.
- **ShadowBoard** for iOS by Phillip Tennen, the idea behind Motion Depth.
- **Mitsuha Forever** for iOS by Ryan Nair, ConorTheDev and Nepeta, which the Visualizer recreates.
- **ColorFlow** for iOS by David Goldman, which Color Flow recreates.
- **Alan Poulain** ([alanpoulain](https://github.com/alanpoulain)), for porting Engram to firmware 3.60, finding functions, and testing on 3.60.
- **Fluid Widget** (Ryu) and **SmokeBoard** for iOS, which Fluid is a faithful recreation of; its simulation follows Pavel Dobryakov's [WebGL Fluid Simulation](https://github.com/PavelDoGreat/WebGL-Fluid-Simulation) (MIT), after Jos Stam's Stable Fluids.
- The Settings page follows the recipe of HENkaku's settings and [Turbo Storage](https://github.com/juanjsebgarcia/vita-turbo-storage) (MIT).
- The installer's HTTPS is [curl](https://curl.se/) (curl license) on [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) (Apache-2.0), and its View QR codes are made by Project Nayuki's [QR Code generator library](https://github.com/nayuki/QR-Code-generator) (MIT).

The same credits appear at the bottom of the Engram page in Settings, as the small description text of a Credits row.

Retail firmware 3.60 and 3.65 only, because it checks SceShell's module NID. 3.60 support is thanks to Alan Poulain (alanpoulain), who ported Engram to it, found the functions and tested it there.

## License

Engram and its installer are [MIT](LICENSE) licensed. The two fonts the installer carries, Poppins and Righteous, are under the SIL Open Font License: their licence texts are beside them in `installer/font`, and in the VPK. curl (curl license), Mbed TLS (used under Apache-2.0) and Project Nayuki's QR Code generator (MIT), which the installer is built with, have theirs in `installer/licenses`, and in the VPK.

## Scroll Animations

The Vita's home screen scrolls vertically, so each effect is Cylinder's idea turned 90 degrees.

| Effect | What it does |
|---|---|
| Stay Put | Icons hold still and fade out while the page slides away |
| Stairs | Columns leave one after another, left to right |
| Cascade | Icons leave one by one in reading order |
| Wave | A ripple runs across the rows as the page moves |
| Chomp | The page splits down the middle and the halves slide apart |
| Vortex | Icons swirl into the middle of the screen and vanish |
| Scatter | Icons fly apart in every direction and fade |
| Cube (Outside) | Pages are the faces of a turning cube, seen from outside. On by default |
| Cube (Inside) | Pages are the walls of a turning cube, seen from inside |
| Hinge | The page swings away on its top or bottom edge |
| Card Flip | The page flips over like a card to show the next one |
| Fan | The page turns and swings out to the side like a fan's blade (Cylinder's EmotionUI, by ViktorX11) |
| Page Slide Up | The pages are a deck of cards: the page you leave slides up off the deck, and the next lies still underneath (Barrel) |
| Page Slide Down | The pages are a deck of cards: the next page slides up onto the deck, over the one you were on (Barrel) |
| Blinds | Each icon flips in place like a slat of a blind |
| Spin | Every icon turns one full circle per page |
| Shrink | Icons shrink to nothing as their page leaves |
| Page Fade | The page fades out as it leaves and in as it arrives |

When several are on, they're applied in the order above. For example, Spin and Shrink together give a spinning shrink, and Cube (Outside) with Page Fade gives a fading cube.

| Setting | Default | |
|---|---|---|
| Scroll Animations | On | This tweak's switch (called Icon Animations before 1.1) |
| Effects | Cube (Outside) | One toggle per effect |
| Randomize | Off | Each scroll uses one of the effects you've turned on, picked at random |
| Intensity | Normal (100%) | 50% to 150%: how far the effects move, turn and fade the icons |
| 3D Icon Tilt | On | The 3D effects turn the icons themselves. Turn it off to flatten them instead, if tilted icons look wrong |
| Fade Out | During the Swipe | When the page you swipe away from fades out. **During the Swipe**: gone by 60% of the way. **As the Next Page Lands**: fully visible until 60% of the way, then gone as the next page settles. **Off**: no fade. The incoming page always stays fully visible, and it works with no effects turned on too |

## Motion Depth

The icons act as a layer floating above the wallpaper. Turn the Vita and they respond to the turn. Hold it still at any angle and they drift back to the middle over a second or two, the way iOS's parallax does.

| Setting | Default | |
|---|---|---|
| Motion Depth | On | This tweak's switch |
| Style | Float and Turn | **Float**: the icons drift against the wallpaper, towards the edge you tilt away. **Turn to Face You**: each icon turns back against the Vita's turn, so it keeps facing you. **Float and Turn**: both |
| Strength | Normal | Subtle, Normal, Strong or Extreme. At Normal the icons float up to about 40 px and turn up to about 25° |

It works with Scroll Animations, including mid-scroll. When the Vita stops turning and the icons are back in the middle, Engram puts every bubble back exactly as SceShell had it.

It reads the gyroscope through `sceMotionGetState`. SceShell already loads SceMotion, and Paf imports it. If sampling isn't running, Engram starts it, and stops it again when Motion Depth goes off.

### Shelved: Shadows and Wallpaper Parallax (1.7)

Neither worked on the console in 1.2 to 1.6, so 1.7 turns both off with `ENGRAM_SHADOWS_SHELVED` in `engram.h` and leaves them out of Settings. A second try at Wallpaper Parallax in the 1.1 test builds (moving one of three widgets that might carry the wallpaper, chosen with a Wallpaper Layer setting, and moving the icons back inside it) was shelved too, with `ENGRAM_PARALLAX_SHELVED`. The code is all still there; set the flag to 0 to bring them back. Their old config keys (`shadows`, `wallpaper`, `shadow_layer`, `shadow_depth`) are still read and written, and do nothing while shelved.

What was learned:

- **Shadows were always drawn over the icons.** The public `Widget::SetBehind` only queues a reorder. `SetBehind_core` reorders straight away and did put the shadow layer before the bubble container (1.4's log: layer child 1, container child 2), but the shadows still showed on top. Paf's draw objects have a depth test (`graph::DrawStyle::depth`), and in Cube (Outside) icons hide behind each other mid-turn, so depth is clearly in play. 1.5 pushed the shadows 16 px back in z, and 1.6 offered six orders and z offsets (Settings > Shadow Layering, A to F). None of them put the shadows behind, going by the user's report; no 1.6 log was fetched. Next to try: read the shadow plane's and a bubble's `DrawStyle` (blend and depth) through `GetDrawObj`, or make the shadows draw objects of the bubble itself.
- **The wallpaper never moved.** The plane `0xF1B811BF` inside each page exists but is hidden with a custom photo theme. 1.4's log showed a widget beside the pages' scroller (`37677DEF`, 13 children for 13 pages, drawn before them), which 1.5 and 1.6 moved, but nothing moved on screen. 1.6's log ruled it out: its first child (`C69A0237`, 960×512, 3 children) is hidden, and its second is a 138×138 widget, not a page-sized one, so it isn't one photo per page. The photo wallpaper's widget is still to be found; it may not be a widget at all, like the default wave. 1.6's log also confirms each arrangement put the layer where intended (A, B and E before the container; C, D and F after it), so it's the depth test and not the order that keeps the shadows on top.

| Setting (shelved) | Default | |
|---|---|---|
| Shadows | On | A round shadow with a crisp edge under each icon, about the icon's size, as in ShadowBoard. It stays down on the wallpaper, 10 px below the icon as if lit from above, and slides with the wallpaper when there's one that moves. So tilting opens a gap between an icon and its shadow, and the icons look like they hover. Works with Motion Depth off too, as still shadows |
| Wallpaper Parallax | On | The wallpaper zooms in 10% and slides the other way as you tilt, half as far as the icons float, as on iOS. This works with a custom theme's wallpaper. 1.3 and 1.4 looked for it in the plane `0xF1B811BF` in each page, which is there but hidden. 1.4's log showed a widget beside the pages' scroller, drawn before them, with one child per page (`37677DEF` on the test console), so 1.5 moves the page's child of that, found by walking up from the page. The Vita's own wave background isn't a widget, because Paf's graphics code draws it (see psp2wpp), so it stays still |

ShadowBoard itself draws a drop shadow behind each icon that moves as you tilt (by the accelerometer, with no settings).

How the shadows are made (1.2):

- **The texture** is a 64×64 circle that Engram draws itself, solid out to 88% of its radius and then fading over the rest, built once with `graph::Surface`'s constructor and `Copy`, and never freed. Vita icons are square images that SceShell shows as circles, so a tinted copy of the icon would have made square shadows. Every byte of a pixel is the same, so the planes are tinted black with `SetColor(0, 0, 0, a)` whatever byte order the format uses.
- **The widgets:** each page on screen gets one layer of Engram's own, a size-0 `plane` made with `Plugin::CreateWidget` from topmenu_plugin's plain `style_plane` (`0x03C69492`). It sits beside the bubble container, not in it, in case SceShell counts the container's children, and just before it in the child list, because Paf draws children in order. Each bubble gets one 132×132 plane in that layer.
- **The draw order:** the public `Widget::SetBehind` doesn't move anything itself. Paf's code shows it posting `{parent, widget, target}` to a request list and returning 0, which is why 1.2 and 1.3 saw the order unchanged and the shadows on top. 1.4 calls `SetBehind_core` (NID `0xD6FB21CB`), which does the move there and then through the parent's `ReorderChild`, and checks the order every frame. That worked (the layer became child 1, the container child 2), but the shadows still showed on top: Paf's draw objects have a depth test (`graph::DrawStyle::depth`), and drawn first at the icons' own z, the shadows made the icons fail it. 1.5 also puts the shadows `shadow_depth` px further back (16 by default). That's a config key with no Settings entry, and it's reread every second, so it can be tuned live in `ur0:data/engram/config.txt`.
- **No stored pointers:** each frame Engram finds the layers and shadows again by their own made-up ids (`0x45475348`, `0x45475353`), under the pages on screen. When SceShell frees a page, its shadows go with it.
- Shadows fade out as soon as a page starts to scroll, and stay hidden while SceShell is animating a bubble (`FindAnim`) and for 1.5 s after the home page appears.
- `IDParam` is filled in by hand: its constructor would import Paf's shared empty string, a variable that a plugin loading before Paf can't rely on.

## Icon Placement

Where the icons rest. Scroll Animations and Motion Depth work on top of it, starting from where it puts each icon.

| Setting | Default | What it does |
|---|---|---|
| Layout | Off (Vita Grid) | **Open Book:** two pages either side of a spine down the middle, angled like a book held open in front of you. The spine is furthest away, so the icons beside it are smaller, and every icon is turned to lie on its page. Each page holds 5 icons, laid out like the five on a die: two on top, one in the middle, two on the bottom. They fill in reading order: the left page's 5, then the right page's, so a full Vita page of 10 fills both. **Sphere:** the page is the near side of a big ball, seen close up, like the Apple Watch's app grid. The layout stays the Vita's, but the icons in the middle are bigger and the ones further out are smaller and turned to lie on the ball. It's spread out sideways to be as wide as the inverted sphere, most at the edges. **Inverted Sphere:** the inside of the ball. The middle is furthest away, and the icons get bigger towards the edges |
| Strength | Normal | Subtle, Normal, Strong or Extreme: how far the book's pages are angled (17° to 46°), or how round the ball is |
| Folders | Off | Lay out the icons in an open folder too, with a layout of their own |
| Folder Layout | Sphere | Open Book, Sphere or Inverted Sphere, for open folders |
| Folder Strength | Normal | The same as Strength, for open folders |

How it works:

- **The layout is worked out from the grid every frame.** SceShell keeps each bubble in its grid slot, and Engram moves, scales and turns it to where the layout puts that slot, much as Scroll Animations does mid-scroll. So the layout follows SceShell: new bubbles, recreated ones and rearranged pages all land in it.
- **A page goes back to the grid while SceShell is working on it.** If SceShell is moving, scaling or turning any bubble on the page (`FindAnim`, as when a folder opens or closes or the icons come in), or one is off the grid (being dragged in edit mode), the page goes back to the grid, leaving SceShell's animations alone. When it's settled, the page eases back into the layout over a quarter of a second.
- **Folders:** opening a folder makes a new widget on the home page, outside the pages' scroller, with a new id each time, and the folder's icons are in an icon container (`0xC6063E76`) inside it, named "0", "1" and so on like the home screen's. Each frame Engram looks for visible icon containers outside the scroller, and only places their icons once they're all on a known grid: the home grid, or the 124 px 3-4-3 grid the probe found beside the pages. The first few containers and open folders it finds are logged (`folder: ...`).
- **Folder icons are made afresh each time a folder opens,** and they take on the turn and scale of the folder's icon on the home screen, which the home layout may have turned. So when the folder layout is off, each icon of an open folder is set upright at full size once, after the folder has finished opening.
- **Changing the layout** eases the old one out, then the new one in. A page coming onto the screen is already in the layout.
- **Not checked yet on the console:** whether tapping an icon follows it to its new place, and which way Paf turns icons (if the book's pages bulge towards you instead of away, the turn's sign is the wrong way round).

## App Page Animation

Tap an icon and its app's LiveArea page opens; swipe left and right to go between the home screen and the pages of the apps you've opened. App Page Animation plays the scroll animations as you do.

| Setting | Default | What it does |
|---|---|---|
| App Page Animation | On | This tweak's switch |
| Effect | Cube (Inside) | One at a time: Cube (Inside), Spin, Shrink, or Random (a different one each swipe). Each page moves as one card, so Stairs, Cascade and Chomp aren't offered, and nor are Stay Put (holding two whole pages still in the middle of the screen covered one with the other), or Vortex, Scatter, Card Flip, Blinds, Hinge, Cube (Outside), Wave and Page Fade (all glitchy on whole pages in testing) |
| Fade Out | Off | When the page you swipe away from fades out: during the swipe, or as the next page lands. An app page's background you can peel off doesn't fade (it ignores every alpha Paf has) |
| Fade In | Off | When the page you swipe to fades in, the home screen as well as an app's page: during the swipe (fully in by 60% of the way), or as it lands |
| Intensity | Normal (100%) | How far the effect moves, turns and fades the pages |

How it works:

- **The home screen and the app pages are one strip.** In `page_top`, `0x9CC405A3` holds it as its first child, and the strip's children are the screens, 960 px apart: the home screen (`0x8FCDE1B9`, 960 wide) at x = 0, then one app page (840 wide; the rest is room for the arrows) per app you've opened. Swiping slides the strip: at x = -960 the first app page is in front. A probe build found this by watching for widgets whose children sit a screen apart sideways.
- **Each page is animated as a whole**, so its background and everything on it go with it. Fading uses the page's meta alpha (`Widget::SetMetaAlpha`), which unlike its colour reaches what's on it; the background you can peel off (the first child of `0xB34A295B`, a 3D `paf::ui::PageTurn`) ignores every alpha, so it doesn't fade.
- **Tried and dropped** (each made the swipes look worse on the console): moving only what's inside each page, easing the effect in and out over time, landing the page early, a farther eye, and turning pages out instead of fading them. Moving the pages themselves does nudge where SceShell stops the strip, since it reads their positions, but the swipes looked smoothest this way.
- **The effects are the scroll ones, turned on their side:** run with the page's length along the swipe (960) and across it (512), then the axes are swapped, so a turn about the horizontal axis becomes one about the vertical.
- Each page goes back exactly as it was when the strip settles. A page SceShell is animating (opening, or peeling off) is left to it.

## Fluid

Colored smoke that swirls as you drag your finger behind the lock screen's clock, like Fluid Widget and SmokeBoard on iOS. The touch still goes through: the lock screen works as usual while the smoke follows your finger. It's on the lock screen only, and it rests while a game or app is running.

| Setting | Where | Default | What it does |
|---|---|---|---|
| Fluid | Lock Screen > Fluid | Off | Smoke on the lock screen, behind the clock |
| Grid Size | Lock Screen > Fluid | 64 x 36 | How fine the smoke is: 48 x 27, 64 x 36, 96 x 54, 128 x 72, HD 160 x 90, HD 192 x 108, HD 256 x 144 or HD 320 x 180 (HD 384 x 216 was taken out in 2.0: SceShell crashed with it on a 3.60 Vita). The HD sizes are a 64 x 36 flow carrying the colour on the finer grid, worked out on three cores. If one is too big for the memory there is, Engram takes the next one down that fits. The home screen's custom fonts share that memory (up to 96 KB of them), so with several loaded and memory tight, the smoke may come out a size smaller |
| Colors | Lock Screen > Fluid | Rainbow | Rainbow, Ocean (blues and greens), Ember (reds and oranges) or Smoke (white) |
| Changing Colors | Lock Screen > Fluid | On | The color moves on as you drag, so the trail keeps its old colors and new ones come in behind your finger, like SmokeBoard Pro. Off, each drag is one color |
| Idle Puffs | Lock Screen > Fluid | On | A puff of color drifts in now and then while you're not touching the screen |
| Frame Rate | Lock Screen > Fluid | 30 fps | How often the smoke moves on: 30 or 60 times a second. Each new picture makes SceShell draw the screen again |
| Fade | Lock Screen > Fluid | Medium | How long the smoke lasts: Short, Medium or Long |

How it works:

- **Stable fluids on the CPU**, on a thread of its own (`EngramFluid`, low priority, on core 1): each frame the velocity is swirled up (vorticity), carried along itself, made free of divergence (Jacobi passes), then the dye is carried along and fades. The dye is drawn into a small RGBA texture on a full-screen plane, stretched to 960 x 544, which smooths it.
- **Touch is read, not taken:** Engram peeks at the front touch panel (`sceTouchPeek`), and the plane has its touch events switched off, so SceShell gets every touch as before.
- **Only while the lock screen shows:** the simulation is made when it comes up and its memory goes back the frame the lock screen goes. The home screen makes its wave and its bubbles' glass again as it comes back, and in the seventh test build, which gave the memory back half a second later, they were gone till a reboot. The Live Area had a Fluid of its own until the sixth test build; it was taken out, with its settings, so the home screen is as it was before Fluid.
- **It rests while a game or app runs,** so their cores and memory are left alone. Engram's music thread looks at the running-app list once a second: any title but the system's own (`NPXS...`) that comes to the front is remembered, and asked after by its id till its process has gone, as the Music app is (the list only holds the app in front, and nothing on the lock screen). The log says when one starts and closes.
- **The memory is Engram's own** (`EngramFluid` blocks), not Paf's heap when it can be helped, as SceShell needs Paf's heap for things like the Music app's covers and songs. It comes in 8 pieces, each a block of Engram's own if SceShell could still have a 256 KB block after it, else from Paf's heap as long as Paf's heap still has 1 MB after, in 64 KB pieces; otherwise the next size down is used. (Until the eighth test build the 1 MB had to be one piece: after Music was quit, with its Live Area and Settings' loaded, there was no such piece, and Fluid gave up even at 48 x 27.) The seventh test build took every block SceShell could spare (420 KB) and 981 KB of Paf's heap for HD 384 x 216, and the home screen lost its wave and its bubbles' glass, and Engram's helper threads couldn't be made, so it ran on one core. The threads are now made before the memory is taken.
- **The colour is 32 bits a cell:** 10 bits each of red, green and blue, rounded up or down at random each step by how near it is, so faint smoke still fades smoothly. It was 16 bits a channel (6 bytes a cell) until the eighth test build, where HD 384 x 216 needed 1.4 MB and never fitted beside SceShell's reserve. - **No picture buffer of its own:** the picture for the texture is drawn, shared between the cores, into the colour set the step has just read, which nothing needs till the next step, and copied into the texture before that starts. Its own buffer (324 KB at HD 384 x 216) kept HD 384 x 216 from fitting once Music had been opened. HD 160 x 90 now needs about 200 KB, HD 192 x 108 about 250 KB, HD 256 x 144 about 380 KB, HD 320 x 180 about 540 KB and HD 384 x 216 about 740 KB. Colour above 4 (where the tone curve is already white) is cut to 4, so a spot drawn over and over starts to fade a little sooner.
- **Waits for the Live Area at boot:** the Live Area loads behind the lock screen, and Fluid takes no memory till it has (the first loading animation SceShell started has stopped, or 30 s in); till then the lock screen shows as it would without smoke.
- **Memory in the log:** the biggest memory block SceShell could have, and Paf's heap's biggest piece and how much of it there is in 64 KB pieces (up to 2 MB), go to the log at the first frame, once the Live Area has loaded, 30, 60 and 120 s in, as the home page shows and hides, with its icons in, before and after Fluid takes its memory, and 5 s after the lock screen goes.
- **Two grids**, as Pavel's simulation has: the flow (velocity and pressure) on one, and the colour on one as fine or finer, carried along by the flow read in between its cells. The colour is what the eye sees, and a fine colour costs far less than a fine flow, which needs the pressure solve. The HD sizes keep the flow at 64 x 36. The colour is kept as 16-bit fixed point in two sets that take turns, so its step can be shared out by rows with no copies. The rows are taken 4 at a time by whichever thread is free: the simulation's own on core 1, a helper on core 2, and on the HD sizes a second helper on core 0, SceShell's UI core, at the lowest priority, so it only gets the time the UI leaves (core 3 is the system's). A helper only joins a step that's still open, so the simulation never waits for one the UI held up. The log gives each core's share of the rows.
- **Speed:** in the fifth test build HD 384 x 216 took 28 to 38 ms a step on three cores, about 250 CPU cycles for each colour cell, and lagged. Most of it was three integer divisions per pixel (the Cortex-A9 has no divide instruction, so each is a library call) and reading the flow afresh for every cell. Now the divisions are a table of reciprocals, the flow is blended between its two rows once per colour row, and each column's place in the flow comes from a table. The colour's step also starts on the helpers with a copy of the flow, while core 1 steps the flow beside them and then joins in (the colour moves with the flow of one step before, which can't be seen). The seventh test build took about 19 ms a step at HD 384 x 216, 60 fps.
- **The texture** has to fit in one of Paf's texture pools. The default pool (256 KB) is too small for HD 320 x 180 and HD 384 x 216 (230 and 330 KB; copy `0x80AF2200`, the error the music player's covers get when it's full), so those go to `ScePafTextSurfaceCache`, where the fifth and sixth test builds' textures went with nothing seen wrong. No other pool is used: the sixth test build put a 320 x 180 texture in What's New's pool, and the Live Area's wave was gone after (one of two suspects, with the Live Area's plane, which is gone too). If neither has room, the next size down is used.
- **Depth:** Paf depth-tests what it draws (see the Shadows notes above), so the plane's draw object's depth mode (`graph::DrawStyle::depth`) is set to 0, off.
- **Static memory:** Engram's `.data` and `.bss` have to end before 0x24000 into its data segment. The sixth test build's 3 KB of speed tables took them past it, and SceShell crashed on its first frame on every boot (Engram's crash guard then turned Engram off). The tables now live in the simulation's own memory.
- `log.txt` gets the time a step takes every 15 seconds.

## Fonts

Put your fonts in `ur0:data/engram/fonts` (`.ttf`, `.otf` or `.pvf`, up to 40). Every list in Fonts shows the fonts it finds there, by file name.

| Setting | Default | What it changes |
|---|---|---|
| Live Area | System Font | The Live Area's font: the home screen, its folders and the apps' LiveArea pages, and its dialogs. Places below on Same as Live Area follow it |
| Lock Screen | System Font | The lock screen's clock and date |
| Status Bar & Notifications | System Font | The status bar at the top of the screen (the clock and the battery) and the notifications |
| Boot Warning | System Font | The warning the Vita shows as it starts, before the lock screen. It works with VitaTweaks' CustomWarning text too |
| Quick Menu | System Font | The quick menu you open by holding the PS button, its buttons and toggles included (and Quick Menu Plus's Restart and Power Off) |
| Apps | System Font | A font for each of 17 system apps: Settings, Music, Videos, Photos, Internet Browser, PlayStation Store, Trophy Collection, Friends, Messages, Party, near, Content Manager, Email, Calendar, PS4 Link, PS3 Remote Play and Parental Controls. Each can be System Font, Same as Live Area, or one of yours |

- **Restart the Vita** after changing the Live Area font or a place's. An app's font applies the next time the app opens.
- **A place on System Font** shows the system's own font, even with a Live Area font set (from 2.1; before, it showed the Live Area font). With a Live Area font set, Engram gives it the system's Latin font from the system's shared memory, which takes none of the home screen's. **Same as Live Area** follows the Live Area font.
- **Use a font with your language's letters**, or a multi-language one if you use more than one (English and Japanese, say). In a place's font, letters it doesn't have come from the Live Area font (the system font with the Live Area on System Font). In the Live Area font and an app's, they show as blanks or boxes.
- **Korean and Chinese on the home screen:** with the Live Area on System Font and a place font set, Chinese text on the home screen is drawn with the Japanese font's kanji, and Korean letters (and the few Chinese characters Japanese doesn't have) show as blanks. Japanese and Latin text isn't affected. It's the cost of keeping the place fonts working there (see How it works).
- **Trimmed fonts for the home screen.** The installer makes a copy of each font with only its Latin letters (Google Fonts' own "latin" set: English and Western European letters, punctuation, the euro sign), in `ur0:data/engram/fonts/latin` under the same name, and the Live Area, lock screen, status bar, boot warning and quick menu read that copy. Most come out a fifth to a half of their size: Poppins 157 to 17 KB, Pacifico 322 to 47 KB, Press Start 2P 115 to 42 KB, M PLUS Rounded 3.3 MB to 33 KB. So most fonts fit in the 96 KB kept in memory, and fonts too big before can be used. Letters a trimmed copy doesn't have (Greek, Cyrillic, Polish and so on, as well as Japanese) show in the system font on the home screen; apps and the keyboard read the whole font. The installer trims fonts as it downloads them and each time it starts, so a font added by FTP or VitaShell is trimmed the next time the installer runs. Only TrueType fonts are trimmed (nearly all of Google Fonts, and most `.ttf` files); a CFF font (most `.otf` files) is used whole. The lists in Settings show the trimmed size, marked "trimmed".
- **Limits on the home screen.** The home screen has little memory to spare (a 3.4 MB font crashed it in testing, and so did 735 KB of fonts together, and three big place fonts held open at once; a 321 KB Live Area font left it without the memory for the wave and the bubbles' glass), so:
  - The Live Area font can be 512 KB at most; the Live Area list marks bigger ones "(too big)", and with one the home screen keeps the system's font. It's read into memory and stays there, unless it's the font opened from its file (below): then Paf itself opens it from its file, through its Latin font slot: Latin letters show in your font, and Japanese text keeps the system's.
  - A place font can be 512 KB at most; the place lists mark bigger ones "(too big)" and Engram leaves them out.
  - The biggest of the Live Area, lock screen, status bar and quick menu fonts (each font counted once, by its trimmed size, however many places have it) is always opened from its file, which the home screen then holds open, so it takes none of the home screen's memory; only one font is. The others are read into memory and share 96 KB there; one that doesn't fit is left out (its text shows the system font). Places on the same font share it (places on the Live Area's font just show the Live Area's). A font over 96 KB, marked "(big: one place)", can only be the one from its file. With Press Start 2P for the Live Area, Comic Neue for the lock screen, Ubuntu for the status bar and Audiowide for the quick menu (154 KB trimmed), Ubuntu is opened from its file, Press Start 2P and Comic Neue go in memory (79 KB), and Audiowide (26 KB more) doesn't fit.
  - The boot warning's font can be up to 512 KB without taking that one place: it's read into memory for the seconds the warning shows, and freed once the warning's gone and the font is done with. The log says when ("boot warning gone").
  - The fonts kept in memory stay within 96 KB all together (the boot warning's isn't counted). At 128 KB, with 116 KB of fonts in, SceShell's biggest free block settled at 128 KB, close to where the wave and the bubbles' glass were lost before.
  - The font lists show each font's size, and a place whose font isn't used shows the system font. About Fonts in Settings explains these rules.

  Apps have far more memory and take bigger fonts, and so does the keyboard (up to 8 MB).
- **Apps need Engram loaded in them:** Engram adds its own line under an app's title IDs in `config.txt` when you give the app a font, and takes it out on System Font (see [Install](#install)). Panoramic Camera isn't offered: it wouldn't open with Engram loaded.
- **Games aren't touched.** Engram never loads into games, and their text is their own.

How it works:

- **The apps:** Paf, the UI library the home screen and system apps are built on, can open a font from memory for each of its four language slots (Japanese, Latin, Hangul and Chinese), given in `paf::Framework::InitParam`. Engram reads your font into its own memory and puts it in those slots as the app starts Paf, through the app's own import of the Framework constructor, so Paf opens it itself, for the whole app. Nothing shared between apps is patched: in a test build, hooking ScePaf's own imports on the home screen reached every app that uses Paf and crashed Settings.
- **The Live Area:** the home screen's Paf gets the Live Area font in its four language slots, as an app does, so it reaches every part of the home screen.
- **The places:** Paf draws a character from its text's font family first, when that family has a font and the font has the character, and falls back to the language slots otherwise. Engram moves each place's text (text widgets, and the text objects of buttons and toggles) to a family nothing else uses, and puts the place's font into that family's font object in Paf's font cache, then has the text laid out again, a few texts at a time. Places on the same font share one family and one copy of it. Fonts are read into the home screen's memory while they fit in 96 KB together; the biggest is always opened from its file, which saves memory but holds the file open, and the home screen has little room for either. The font object is kept for the whole boot, so each font goes in once. Paf loads at a different address each boot, so Engram reads the addresses it needs from Paf's own code, after checking that Paf is the 3.60 or 3.65 build it was written for. The two builds differ, but not in anything Engram reads: the same code is at the same offsets in both.
- **The places with the Live Area on System Font:** left alone, Paf fills its Korean and Chinese slots with system fonts it opens by number, and opens them again from time to time. Each time, a place font Engram had just put in stopped drawing. So Engram points those two slots at the system's Japanese font, which Paf has open already, and Paf has nothing to open by number. The real Korean and Chinese fonts would each stay open as a file, and the home screen has no room to spare for that.
- **Engram only ever opens fonts.** In testing, asking a font for a letter or closing one while Paf was drawing crashed the home screen, so Engram does neither.
- **The boot warning** is shown before the home screen is fully up, so Engram starts its place font check the moment Paf starts, and the warning comes up in its font from the start.

## Settings file

Settings are saved to `ur0:data/engram/config.txt`, and the home screen picks up changes within a second, with no restart needed.

## Engram Installer

| LiveArea | Download fonts |
|---|---|
| ![Engram Installer's LiveArea: the Engram Installer title, "Home screen and lock screen tweaks for the PS Vita", a What's in 2.0 paragraph, the Start gate, and a fan of cards for Fonts, Visualizer, Fluid, Coverflow and Animations](screenshots/installer-livearea-2.0.png) | ![Download fonts filtered to the Display category: 474 of 1,961 families, cards for Black Ops One, Lobster Two, Changa One, Bungee, Alfa Slab One and Baloo 2, each sampled in its own letters, with an A to Z rail on the left](screenshots/installer-download-fonts.png) |
| The installer's **LiveArea** in 2.0: what's in 2.0 on the left, the Start gate in the middle, and a fan of cards for Engram's new features (Fonts, the Visualizer, Fluid, the Coverflow player and Loading Animations) along the bottom. The buttons along the top are the system's own. | **Download fonts**, filtered to the Display category: 474 of Google Fonts' 1,961 families, each card sampled in its own letters (here, the font's name). The chips sort and filter by popularity, category and language and change the sample, the rail on the left jumps to a letter, and choosing a card opens its page, where **Download to Engram** puts it in Engram's fonts folder. The bottom bar counts the fonts already in Engram's folder. |

`engram_installer.vpk` is an app that does the installing for you. Its menu:

- **Install or update Engram** copies the plugin to `ur0:tai` and adds its lines to taiHEN's `config.txt` (steps 1 and 2 of [Install](#install)), keeping a copy of the config from before.
- **Add the fonts** is a switch. With it on, installing also puts Poppins and Righteous, the app's own fonts, in Engram's fonts folder, to choose in its Font settings.
- **Download fonts** has every font family on [Google Fonts](https://fonts.google.com), about 1,960 of them, laid out the way its website shows them: a search box (by name or designer, typed on an on-screen keyboard), chips to sort by popular, trending, newest or name and to filter by category and language, and a card for each family with a sample in its own letters (a sentence, its name, the alphabet, numbers or your own text). A family's page has more of it in its letters, its designer, styles, the languages it has letters for and its size, and **Download to Engram** puts it in Engram's fonts folder, `ur0:data/engram/fonts`, to choose in its Font settings; Square twice deletes it from there. The home screen takes fonts up to 512 KB, so the Japanese, Korean and Chinese ones (several MB) are for apps and the keyboard. The list is the one Google's website loads, asked for each time the app runs and kept in `ux0:data/engram_installer`, with the previews, so it shows at once and with no network.
- **Check for a new version** asks GitHub for the latest release. If there is a newer one, it downloads that release's installer, checks it against the SHA-256 GitHub lists, and has the Vita install it over the one running.
- **Uninstall Engram** takes the plugin and its lines out. Your settings and fonts stay.
- **My other projects** shows the author's other plugins and apps for the Vita, each with photos and what it does. **Download** lists a project's releases with their notes, and installs the newest one through the Vita's own installer; an older release can be read about and opened on GitHub. A plugin's install is its own installer app, which then puts the plugin in and keeps it up to date. Everything downloaded is checked against the SHA-256 GitHub lists for it.

The photos, releases and notes in My other projects come from GitHub as you open it, and are kept in `ux0:data/engram_installer`, so they show at once the next time, and with no network.

Enter and back are the Vita's own: O and X on a Japanese console, X and O elsewhere, or as "○ Button Behavior" in HENkaku Settings has them.

## Install

**With the installer:** install `engram_installer.vpk` with VitaShell, open **Engram Installer**, choose **Install or update Engram**, then restart the Vita. It does steps 1 and 2 below for you, puts in the kernel plugin (step 4) too, and keeps a copy of your `config.txt` from before (`config.txt.engram-installer-old`, beside it). Its **Check for a new version** asks GitHub for the latest release and can download it and update itself; choose Install or update Engram again afterwards. **Uninstall Engram** takes both plugins and their lines out, and leaves your settings and fonts in `ur0:data/engram`.

**By hand:**

1. Copy `engram.suprx` to `ur0:tai/engram.suprx`.
2. Add it to `ur0:tai/config.txt` in **three** places:
   ```text
   *main
   ur0:tai/engram.suprx

   *NPXS10015
   ur0:tai/henkaku.suprx
   ur0:tai/engram.suprx

   *NPXS10016
   ur0:tai/henkaku.suprx
   ur0:tai/engram.suprx
   ```
   Your `config.txt` most likely has the `*NPXS10015` and `*NPXS10016` sections already, with `henkaku.suprx` in them. Add Engram's line to them rather than making new ones.

   `*main` is the home screen. `*NPXS10015` is the Settings app, and that line adds the settings page. `*NPXS10016` is the same Settings app when the system or another app opens it for you, so the page is there too; HENkaku and other Settings plugins are listed under both the same way. If you have other Settings plugins, such as Turbo Storage, put Engram's line **straight after `henkaku.suprx`** in both. Then Engram adds its rows after Turbo Storage's, and both fit. Listed after Turbo Storage, Engram leaves out Fonts > Apps instead, and its page says why.
3. **Fonts > Apps** needs nothing from you here. An app's font only works with Engram loaded into the app, so when you give an app a font in Settings, Engram lists itself under the app's title IDs in the `config.txt` taiHEN uses. When you set the app back to System Font, it takes itself out again, so it isn't loaded into apps it does nothing in. An app set to Same as Live Area follows the Live Area font: Engram lists itself under the app whenever the Live Area has a font.

   Engram only touches its own line under these apps' sections. It never changes `*KERNEL`, `*main`, `*ALL`, Settings' sections or anything else. Before each change it copies the file to `config.txt.engram-old`, and the first time, it keeps the file as it was in `ur0:data/engram/tai_config_original.txt`. It then asks taiHEN to read the file again, so the change applies the next time you open the app, with no reboot. If Engram is already under `*ALL`, it's in every app and nothing is changed. A section Engram adds looks like this:
   ```text
   *NPXS10009
   ur0:tai/engram.suprx
   ```
   | App | Title IDs |
   |---|---|
   | Music | NPXS10009 |
   | Videos | NPXS10010, NPXS10085 |
   | Photos | NPXS10004 |
   | Internet Browser | NPXS10003, NPXS10090 |
   | PlayStation Store | NPXS10002 |
   | Trophy Collection | NPXS10008 |
   | Friends | NPXS10006 |
   | Messages | NPXS10014 |
   | Party | NPXS10001 |
   | near | NPXS10000 |
   | Content Manager | NPXS10026 |
   | Email | NPXS10072 |
   | Calendar | NPXS10091 |
   | PS4 Link | NPXS10013, NPXS10098 |
   | PS3 Remote Play | NPXS10012 |
   | Parental Controls | NPXS10094 |

   Camera runs as Photos (NPXS10004), so a Photos font loads Engram into Camera too. Settings (NPXS10015 and NPXS10016) has its line from step 2, and Engram leaves it alone. Engram never lists itself under Panoramic Camera (NPXS10095): it won't open with Engram loaded.

4. Copy `engram_kernel.skprx` to `ur0:tai/engram_kernel.skprx` and add it under `*KERNEL` (at the top of `config.txt`):
   ```text
   *KERNEL
   ur0:tai/engram_kernel.skprx
   ```
   It keeps music playing with the screen off, and brings the covers, the visualizer and the keyboard's keys. Engram works without it, without those. Kernel plugins load only at boot.
5. For Fonts, put your fonts in `ur0:data/engram/fonts`. Engram makes the folder the first time it runs.
6. Reboot.

If `shelltheme` is also in `*main`, its page covers the native home screen, so you won't see Engram. Test Engram with shelltheme off: create `ur0:data/shelltheme/disabled`, or remove its line.

### Troubleshooting

- **No Engram in Settings → System, but the home screen effects work:** the line under `*NPXS10015` or `*NPXS10016` is missing. Engram only adds its Settings entry when it's loaded into the Settings app itself, and Settings runs under either title ID. Each "in Settings" heading in the log names the one it ran under.
- **Nothing works at all:** taiHEN reads `ux0:tai/config.txt` instead of `ur0:tai/config.txt` if the ux0 one exists. Add the lines to whichever one your Vita uses.
- **Engram worked, then stopped after a crash:** the failsafe turned it off. Change the setting you think caused it, turn the **Engram** switch at the top of the page back on, then reboot. Please send the log (see [Safety and diagnostics](#safety-and-diagnostics)).
- **Another plugin's Settings entry disappeared** (Turbo Storage's, say): put Engram's line straight after `henkaku.suprx` under `*NPXS10015` and `*NPXS10016`, as in [Install](#install).
- **A font shows blanks or boxes:** it doesn't have your language's letters. Use one that does, or a multi-language font.
- **A font is marked "(too big)" or "(big: one place)":** "(too big)" is more than the home screen can take: over 512 KB. "(big: one place)" (over 96 KB) is used for one font only, the one opened from its file: the biggest of the Live Area, lock screen, status bar and quick menu fonts, and the others on the same font. The rest are left out if they don't fit together in 96 KB: the lists show each font's trimmed size. The boot warning takes fonts up to 512 KB without that mark. Use a smaller font, or the same big font, for the rest. It still works for apps.
- **An app's font doesn't change:** close and reopen the app. If it still doesn't, look for `tai config` lines in the log: they say what Engram changed in `config.txt`, or why it couldn't. Lines written by an earlier Engram, or by hand, get tidied up the next time you change a font.
- **`config.txt` looks wrong after a font change:** the copy from before the change is `config.txt.engram-old` beside it, and the one from before Engram ever changed it is `ur0:data/engram/tai_config_original.txt`. Copy either back over `config.txt` with VitaShell, then reboot.
- **Anything else:** open an issue with your firmware version, your `config.txt`, and `ur0:data/engram/log.txt` attached (and `kernel_log.txt` beside it, for the music, screen-off and keyboard features).

## Safety and diagnostics

- **The Engram switch** is at the top of the Engram page. It's on while Engram is running normally.
- **The failsafe:** from each boot until Engram has run for 30 seconds, `ur0:data/engram/booting` counts the boots that didn't get that far. After two in a row, the next boot writes `ur0:data/engram/disabled`, Engram stays off, and the Engram switch shows Off. While it's off, Engram changes nothing: not the home screen, not Settings' font, not the apps'. Its Settings page still opens, so you can turn it back on.
- **Turning it back on:** change the setting you think caused the crash, turn the Engram switch on (that deletes `disabled`), then restart. Turning on Scroll Animations, Motion Depth, App Page Animation or an Icon Placement layout also deletes it. You can turn the switch off yourself, too, to stop all of Engram from the next restart.
- **Please send the log** if the switch turned off by itself after a crash: open an issue at [github.com/chazzarchibald-ops/engram-vita/issues](https://github.com/chazzarchibald-ops/engram-vita/issues) with `ur0:data/engram/log.txt` attached, and `log.old.txt` too if it's there. The log notes each start of Engram in the home screen, Settings and apps, which fonts it loaded and how much memory was free, each place's text it moved to its font, and what it found if anything didn't match. The Engram switch's info text in Settings says the same.
- **Hold L at boot** to skip Engram for that boot. On Ensō this skips the home screen's other plugins too, shelltheme included.
- **With an app in front, Engram rests.** SceShell hides the home page then, and Engram stops sampling the motion sensor (if it was the one that started it) and does nothing else until the home page shows again. Engram loads into the home screen, the Settings app, and the system apps that have a font in Fonts > Apps, never into games.
- With the pages and the Vita both still and Icon Placement off, Engram changes nothing. It only touches bubbles on pages that are mid-scroll, remembers how each one looked first, and puts every one back exactly when its page settles. If SceShell moves a bubble itself mid-scroll (folders, recreated bubbles), Engram takes SceShell's value as the new resting state instead of fighting it.
- Every Settings hook is an import hook that passes through anything that isn't Engram's. If something doesn't match, the page simply doesn't appear.

Log: `ur0:data/engram/log.txt`, and the kernel plugin's `ur0:data/engram/kernel_log.txt`. Each line starts with the time since the Vita started in ms, on the same clock in both, so they line up. Both are written only while the Logging switch is on, and each keeps the last boot's beside it (`log.old.txt`, `kernel_log.old.txt`). At boot, Engram's log lists the plugins loaded into the home screen (SceShell), and the kernel plugin's log lists the kernel plugins, each with the memory its code and data take. Memory a plugin asks for as it runs isn't counted.

## How it works

The probe found that the home screen (`page_top` in `topmenu_plugin`) has a scroll box (`0x0E61B084`). Its first child is a plane that moves as you scroll, and the pages hang off that plane 512 px apart. So each frame, a page's offset from the screen is `plane.y + page.y`, and its progress is that offset divided by 512. Engram registers a `MainThreadCallList` callback, which Paf runs every frame on its main thread. The callback works out each page's progress, then sets position, scale, rotation and alpha on that page's 138×138 bubbles in container `0xC6063E76`.

The 3D effects (cubes, hinge, card) turn the page about a horizontal axis, then project it with a perspective of 1000 px. Each icon's position and scale come from that projection, and with tilt on, the icon is also rotated about X.

The Settings page uses the same recipe as HENkaku and Turbo Storage ([vita-turbo-storage](https://github.com/juanjsebgarcia/vita-turbo-storage), MIT). It hooks SceSettings' `sceKernelLoadStartModule` and waits for `system_settings_core`. Then it splices a `setting_list` into the System page's XML, backs the rows with a private `/CONFIG/ENGRAM` registry namespace that reads and writes the config file, and resolves the row text through `scePafToplevelGetText`.

## Build

You need [VitaSDK](https://vitasdk.org) and Paf's C++ headers from [ScePaf-RE](https://github.com/GrapheneCt/ScePaf-RE), which aren't included here. Engram was built against a lightly modified copy of them (its `paf/math/math.h` defines the vector classes), so the current upstream may need small changes.

Unmodified ScePaf-RE builds Engram at commit `6129e91` (2025-09-01). The next one, `7b1d3b6` ("Updated everything"), doesn't: its `paf/common/halt_assert.h` defines a global `Log` object in the header, which needs a C runtime to construct and destroy, and Engram has none (the link fails on `__dso_handle`, `__aeabi_atexit` and `empty_string`).

```sh
git clone https://github.com/GrapheneCt/ScePaf-RE
git -C ScePaf-RE checkout 6129e91
```

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DPAF_HEADERS_DIR=/path/to/ScePaf-RE/include
cmake --build build
```

The plugin is `build/engram.suprx`.

The kernel plugin is in `kernel/` (no Paf headers needed). Leave the build type unset: its CMake file sets `-O2` and turns off VFP and NEON, which kernel code mustn't use.

```sh
cmake -S kernel -B kernel/build -G Ninja
cmake --build kernel/build
```

That makes `kernel/build/engram_kernel.skprx`.

The installer is in `installer/`, and bundles the two plugins you just built:

```sh
cmake -S installer -B installer/build -G Ninja
cmake --build installer/build
```

That makes `installer/build/engram_installer.vpk`. If the path to `engram.suprx` has a space in it, the VPK isn't packed, so build from a folder without one.

## Status

**1.6** adds the installer and the changes in the [changelog](CHANGELOG.md).

**1.5** is the second public release. Its test builds were numbered 1.1, so "1.1" further up this README means the work that led to 1.5. Fonts was tested on a retail 3.65 Vita, alongside Turbo Storage, Tweaks, CustomWarning and Quick Menu Plus.

**1.0** is the first public release. The notes below refer to development builds by their own numbers (1.1 to 1.7, in that order), which all came before it; 1.0 is the same code as 1.7.

**Works on the console** (2026-11-06, retail 3.65, LiveArea NoLimits with 13 pages). The Settings page appears under System, toggles apply within a second, and both cube effects animate. Each scroll animates the 20 bubbles on the two pages on screen.

Findings from getting there:

- **Register the frame callback from SceShell's main thread.** Calling `MainThreadCallList::Register` from our own thread, as soon as Paf's stubs resolved, crashed SceShell early on every boot. Registering from SceShell's `sceAVConfigRegisterCallback` import, as shelltheme does, is stable.
- **The scroll box appears about 90 frames after `page_top`.** Engram has to keep looking for it rather than look once.
- **Rotation is in radians.** The widget kept exactly the value Engram set, and the cube looks right.
- **Never read alpha back from a bubble.** The Paf headers' `m_color` always read fully opaque, even right after `SetColor`, so Engram never saw that it had faded anything and never restored it. That is why Card Flip, Blinds and a Fade Out Previous Page option left icons invisible, while Page Fade (which ends each swipe almost fully opaque) looked fine. Engram now remembers the alpha it set, always sets alpha back to full when a page settles, and treats bubbles as untinted white. Blinds and Fade Out Previous Page were removed before this was found, and are back now that it's fixed.
- **Restore scale and rotation to SceShell's own values.** Some bubbles (four on the test console, likely folders) rest at 98% scale. A build that only took scale once it was exactly 1, and handed it back to SceShell whenever it changed, never animated those bubbles, so only some icons turned in 3D. SceShell didn't write scale, rotation or alpha mid-scroll in any logged session.

As of 2026-11-07 all 15 effects and Fade Out Previous Page work on the console.

**1.1 (2026-11-07):** the Live Area category and Motion Depth. The first console run showed:

- The gyro works. `sceMotionGetState` reports angular velocity in rad/s (about 1 to 2 rad/s for a quick turn), and SceShell already has sampling running.
- A bubble has no child widgets: it draws its icon itself. So a drop shadow needs a new widget behind each bubble.
- **Don't set a property SceShell is animating.** Setting a property without a timer replaces that property's running animation (each property has its own anim id: `ANIM_MOVE`, `ANIM_SCALE` and so on). Motion Depth started moving the first page's bubbles while SceShell was still bringing them in after boot. That left most of them invisible and one stranded near the top of the screen. Now a page that is only tilting skips any bubble on which `Widget::FindAnim` finds one of SceShell's animations, and Motion Depth waits 1.5 s after the home page appears.

What the log still has to confirm:

- `motion: sampling started` or `was already running`, and a few `motion: gyro ...` lines. These confirm the gyro's units (assumed rad/s) and which way each axis turns. If the icons move the wrong way, the sign of that axis flips in `depth_apply`.
- `wallpaper: ...`, once: whether the page has plane `0xF1B811BF` and whether it's shown, then each page's widgets and the ones beside the pages, to find where the wallpaper really is.
- `shadows: ...`, the texture, the first shadow, and the draw-order calls. In 1.2, `layer->SetBehind(container)` left the shadows drawn on top of the icons. 1.3 tried all four `SetBehind`/`SetForward` combinations: each returned 0 and left the order as it was. 1.4 logs `SetBehind_core: ...` with the order after the move, which should show the layer before the container. If anything fails four times, shadows give up for that boot.
- `wallpaper ...`: the wallpaper plane Engram found and whether it was visible.
- `home page visible=...`, to learn whether SceShell hides the home page while an app is in front. If it does, Motion Depth can stop sampling then, to save battery.

Not checked yet:

1. **Scale origin:** does Shrink shrink icons about their centres, or drift towards a corner?
2. Edge cases: dragging an icon to another page in edit mode, opening a folder mid-scroll, and pulling past the first or last page.
