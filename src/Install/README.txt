Star Trek: Deep Space Nine - The Fallen
=======================================

This folder holds Defiant, a new build of the 2002 game made to run on
current systems. The game's data is not included: it comes from your own
retail CD-ROM.

What you need
-------------

- Windows 10 or 11, 64-bit; or a 64-bit Linux as new as Ubuntu 24.04,
  with X11 or Wayland.
- On Windows, a graphics driver with Direct3D 12 (feature level 11.0) or
  Vulkan 1.3; on Linux, one with Vulkan 1.3.
- The retail CD-ROM, version 1.0: the US or the European disc.

Installing
----------

1. Make an image of the disc, a .iso file, and put it in this folder,
   beside the System folder. (A .bin/.cue, .mdf or .nrg image has to be
   turned into a .iso first.)
2. Start System/DS9.exe (System/DS9 on Linux).

The first time, the game copies its data out of the image into this folder
and checks every file against the list of the disc's files it carries. That
takes a minute or two. The image is only read: it stays where it is, and
you can delete it afterwards if you like.

Instead of an image here, you can start the game once with

    DS9.exe -install=<path>        (on Linux, ./DS9 -install=<path>)

where <path> is the image somewhere else, the drive the disc is in, or a
folder with a copy of the disc's files. The same option installs the data
again over an earlier install.

The retail disc, version 1.0, is supported in its US and European
pressings, which differ in two small files; the install finds out which
yours is, and System/Installed.sha1 says so on its first line. If a file on
the disc is missing or doesn't match, the install stops and says which one;
System/Install.log keeps what it did. The intro movie is the exception: a
disc without it installs the rest, and the game starts without the intro.

Your settings, saves and logs stay in this folder, as they did with the
original game.

Settings
--------

The game's own menus set what they always did, and the color depth on the
Video tab is 32-bit unless you choose 16. The newer settings are in
System/DS9.ini, which the game writes on its first start; change them
there while the game is not running, on the Advanced tab of the options,
or in the game's settings overlay.

The Advanced tab, last in the options window, has the settings the overlay
has, except the render device (the Video tab's Change button) and room
reverb (the Audio tab). Each change is saved at once; the status bar at
the bottom says what a setting does, and when a change takes effect if it
isn't at once. A line drawn dim can't be changed yet, and its help says
why: ambient occlusion, for one, needs the ray-traced shadows on.

F7, or the gamepad's Back button (unless you have bound them to something
else; in the console, SETTINGS), opens the settings overlay over the game,
which pauses while it is open (except the main menu, which runs on as it
does behind the game's own menus). Up and down pick a setting, left and
right or Enter change it, Tab or the shoulder buttons go to the next page,
and Escape, F7 or B close it; the mouse can point and click too. Each change
is saved at once. Most take effect at once; the graphics device's own
settings take effect as the overlay closes, when the graphics start again,
and a new render device restarts the game. Each line says which.

In [WinDrv.WindowsClient]:

  FullscreenViewportX, FullscreenViewportY
      The full-screen size. 0 and 0 take the desktop's size. Full screen
      is a borderless window over the whole display, whatever the size.
  Monitor=0
      The display the game and the intro movie open on, with more than
      one. 0 is the desktop's main display; 1, 2 and so on are the
      displays as the game numbers them, which the settings overlay lists
      with their names, sizes and places (and the log, as Display 1 and
      so on). One that isn't there plays on the main display. On Linux
      with Wayland, a game in a window opens where the desktop puts it,
      since a window can't place itself there, but full screen fills the
      display chosen.
  HorPlusFOV=True
      On a wide frame, keep the height of view a 4:3 frame has and see more
      at the sides. False crops the view instead, as the original did.
  MenusAt4By3=True
      On a wide frame, draw the menus in a 4:3 part in the middle.
  OptionsScale=0
      The size of the options window (Options in the main menu), which
      the original drew the same size in pixels at any resolution, so it
      looked small on a large display. 0 picks the largest whole size
      that fits the screen: 2 at 1920x1080, 3 at 2560x1440, 4 at
      3840x2160. 1 draws it at the original's size; 2, 3 and so on pick
      a size of your own.
  MaxFrameRate=0
      The most frames a second, 10 or more. 0 leaves only the game's own
      limit, 200: its world can't tick faster than that, and would run
      fast if it did. On a display faster than 200 Hz, a rate it divides
      evenly (120 at 240 Hz, say) moves more smoothly.
  UseGamepad=True
      Play with a gamepad, plugged in at any time. The default controls:
      the sticks move and look, the right trigger fires, the left one
      alt-fires, A jumps, B crouches, Y changes weapon, X uses the selected
      item, the shoulder buttons go through the items, and the pad picks
      weapons. In [Engine.Input] of User.ini they are Joy1 to Joy16, JoyX,
      JoyY, JoyU and JoyV, and JoyPovUp and the like.
  RawMouse=True
      The mouse's own motion, without the desktop's acceleration.
  Metrics=Off
      A performance overlay in the top right corner. Normal shows the
      frame rate; High shows the frame rate and frame times, the time the
      game and the drawing took, and what was drawn. F12 steps through
      Off, Normal and High (unless you have bound F12 to something else;
      in the console, METRICS does the same, and METRICS OFF, NORMAL or
      HIGH picks one).

On Windows the game draws with Direct3D 12, or with Vulkan if you
choose: in Options, Video, Change restarts the game and asks which. (In
DS9.ini, GameRenderDevice and WindowedRenderDevice in [Engine.Engine] are
D3D12Drv.D3D12RenderDevice or VulkanDrv.VulkanRenderDevice.) If the one
chosen can't start, the game tries the other. On Linux it draws with
Vulkan.

In [VulkanDrv.VulkanRenderDevice], which the game adds to DS9.ini, and in
[D3D12Drv.D3D12RenderDevice] on Windows:

  UseVSync=False
      True waits for the display's refresh, as the original did in full
      screen, without tearing.
  MultiSamples=1
      Smoother edges: 2, 4 or 8 samples a pixel. 1 draws as the original.
  Anisotropy=1
      Sharper textures at a slant: up to 16. 1 filters as the original.
  SmoothMaskedEdges=True
      With MultiSamples above 1, smooths the edges that see-through
      textures cut inside a surface (grates, railings, foliage) as well,
      keeping their shapes. With MultiSamples=1 it does nothing; False cuts
      them as the original did.
  RayTracedShadows=False
      True adds shadows traced on the graphics card to the original
      lighting: actors and movers cast them, grates cast them through
      their holes, and lights no longer shine through walls. It needs a
      card that traces rays (in Vulkan, with ray queries) and only Vulkan
      draws them; elsewhere the game draws as before.
  RayTracedAO=False
      With RayTracedShadows, True darkens corners, creases and the ground
      under things as well (ambient occlusion), traced the same way.
  RayTracedSoftShadows=False
      With RayTracedShadows, True softens the shadows' edges, the more the
      further from what casts them, as lights have a size. Both cost frame
      rate on top of RayTracedShadows.
  RayTracedBounce=2
      With RayTracedShadows, lets some light bounce back into the shadows,
      so a shadow in a lit room is dim rather than black: 1 gives back as
      much as the room around reflects, more gives back more, and 0 none.
      It never gives back more than the shadows took away, and costs next
      to nothing.
  UnclampedLightMaps=False
      True lets light go past where the original stopped it, up to twice
      as bright: pools of light keep brightening towards the lamps rather
      than flattening out, colored lights keep their color where they
      overlap, and characters under bright light are lit brighter too.
      What goes past full fades smoothly towards white. Light the
      original didn't stop looks just as it did. With
      UseMultitexture=False the world's light stops at full, as before.

The game keeps the graphics pipelines it has used in System/VulkanDrv.cache
(System/D3D12Drv.cache with Direct3D 12) and makes them all as it starts,
so that a new mix of effects doesn't make a frame stutter the first time
it's seen. The file needs nothing from you: a new graphics driver makes the
game set it aside and start another, and deleting it is safe.

Brightness is the game's own setting (F11, or the menus); it no longer
changes the whole desktop's gamma.

Screenshots
-----------

F9, or Print Screen (unless you have bound it to something else), saves
the frame as a PNG file in the Screenshots folder, beside System:
Shot0000.png, Shot0001.png and so on, with no limit. The game says the
file's name on screen. In the console, SHOT does the same. The original
wrote System/Shot0000.bmp to Shot0255.bmp.

Room reverb
-----------

With an EAX sound card, the original gave each area's sounds the echo of
the place they were in: a stone room, a hallway, a cave, under water. This
build has that reverb itself, on any sound card. It is off by default, so
the game sounds as it always did. To turn it on, in the audio options pick
"Defiant Positional Audio with Reverb" under 3D Sound Providers, and tick
Use Reverb. (In DS9.ini, [Miles.MilesAudioSubsystem]:
AudioProvider=Defiant_Positional_Audio_with_Reverb and UseReverb=True.)
With it, sounds behind walls are also muffled, as they were with EAX.

Measuring how fast it runs
--------------------------

Started with -benchmark (DS9.exe -benchmark on Windows, ./DS9 -benchmark
on Linux, in the System folder), the game measures itself and stops: it
goes to eight maps, stands at four places on each with the game paused,
and times its frames there, without waiting for the display. It uses the
Vulkan device, whichever one you play with, at your settings' size. On a
graphics card that traces rays it times every ray tracing mode, whatever
your settings say, each one several ways: as the game traces it, with the
rays the game leaves out because they can't change the picture, and with
other ways of going about it that should draw the same picture, and it
checks that they do. It takes about a quarter of an hour. None of your
settings change.

The results are in System/Benchmark.log, one "Benchmark:" line for each
place and mode, with the same account of your system that DS9.log has.
Where two ways drew different pictures, the first few pairs of them are
in the Benchmark folder, beside System. Those are what to send with a
report of how the game runs.

After -benchmark, BENCHMAPS=M01_SiskoL1A,M04_WorfL1b picks the maps,
BENCHCAMERAS=2 how many places on each, BENCHFRAMES=300 how many frames
each measurement times (120 unless you say), BENCHMODES=off,full which
modes, and BENCHDEVICE=D3D12Drv.D3D12RenderDevice measures the Direct3D
12 device instead, which traces no rays.

When something goes wrong
-------------------------

System/DS9.log says what the game did on its last run: the build, your
system, graphics card and driver, displays, sound device and settings, the
maps it loaded and how fast each one ran, and, after a crash, where it
crashed. On Windows a crash also leaves System/DS9.dmp. Include them with a
report; System/Install.log too if the install went wrong.

Licenses
--------

The Licenses folder holds the licenses of the third-party code built into
the game: SDL, miniaudio, volk, the Vulkan Memory Allocator, the Vulkan
headers, stb, unshield and zlib.
