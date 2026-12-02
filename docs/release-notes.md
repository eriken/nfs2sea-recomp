## Changes in 0.3.29

Need for Speed II: Special Edition running natively on Apple Silicon Macs.
Bring your own Windows SE disc image (ISO or CUE/BIN); the launcher prepares
the game on first launch. No game files are included.

- Widescreen races, sharper rendering up to native Retina resolution, and improved texture filtering and fog.
- Controller support with hotplug, mouse support in menus, Tab screenshots and saved race progress.
- Requires macOS 15 or later. Signed and notarized by Apple.
- Source code is now available under the BSD 3-Clause License.

## Changes in 0.3.28

Need for Speed II: Special Edition running natively on Apple Silicon Macs.
Bring your own Windows SE disc image (ISO or CUE/BIN); the launcher prepares
the game on first launch. No game files are included.

- Widescreen races, sharper rendering up to native Retina resolution, and improved texture filtering and fog.
- Controller support with hotplug, mouse support in menus, Tab screenshots and saved race progress.
- Requires macOS 15 or later. Signed and notarized by Apple.
- Source code is now available under the BSD 3-Clause License.

## Changes in 0.3.27

- Simplify the macOS installer so it contains only the launcher and the Applications shortcut.
- The installer is signed with Developer ID and notarized by Apple.

## Changes in 0.3.26

- The macOS installer and launcher are now signed with Developer ID and notarized by Apple.

## Changes in 0.3.25

- Point and click in the in-game menus using the original game cursor.
- Match mouse input to the visible menu area in windowed and fullscreen modes, including Retina displays.
- Ignore clicks in the black borders and release held buttons when the game loses focus.

## Changes in 0.3.24

- Redesign the launcher with a circuit display, a prominent Launch button, and grouped display and startup settings.
- Choose a disc image from the launcher’s main screen on first run.
- Move imported game assets to `~/Games/NFS2SEA`. Existing saves and settings stay in Application Support.

## Changes in 0.3.23

- Keep the launcher available in the background while the game is running so app switching can return to it.
- Add Return to Game instead of automatically redirecting launcher activation to the game.

## Changes in 0.3.22

- Press Tab to save PNG screenshots to Pictures/NFS II SE.
- Capture the selected render resolution, brightness and widescreen view in races and menus.
- Avoid repeated captures while Tab is held, preserve earlier screenshots and keep playing if a save fails.
- Add screenshot checks for Original, Enhance, Enhance 2x, Native and software rendering.

## Changes in 0.3.21

- Use hardware bilinear texture filtering and retain the supplied texture mipmaps.
- Smooth mip transitions with trilinear filtering and use up to 8× anisotropic filtering on supported drivers.
- Keep texture edges isolated, honour clamp/wrap and point sampling, and preserve palette and upload ordering.
- Restore table-based and iterated-alpha Glide fog, including colour changes and multipass modifiers.
- Add GPU filtering and fog regressions at Original, Enhance, Enhance 2x and Native resolutions.

## Changes in 0.3.20

- Make the in-game brightness setting affect menus and races in every Video mode.
- Apply gamma correction to the completed image while preserving transparency, 4× MSAA, and the original scene textures.
- Share brightness changes across the software menu and Glide rendering contexts.
- Add GPU brightness checks for Original, Enhance, Enhance 2x, and Native, including neutral brightness, black and white levels, and invalid gamma values.

## Changes in 0.3.19

- Replace Graphics and the separate Fullscreen toggle with Video modes: Original, Enhance, Enhance 2x and Native.
- Keep the existing rendering levels and window sizes for the first three modes.
- Render Native fullscreen at the display drawable's pixel resolution, including Retina pixels, with 4× MSAA.
- Preserve 4:3 presentation and support full-width widescreen races, software backgrounds, transparency and clipping at non-integer render scales.
- Migrate existing fullscreen preferences to Native and retain existing windowed rendering levels.
- Add Native-resolution GPU checks and video-mode mapping regressions.

## Changes in 0.3.18

- Hide Location in single-player and multiplayer Tournament modes and automatically select the next unfinished track in the existing order.
- Skip completed tracks in older Tournament saves, including events previously raced out of order.
- Add Reset Tournament Progress to the launcher with a confirmation dialog. Restart from the first track with cleared standings while retaining car and opponent settings.
- Keep Single Race and Knockout saves unchanged when resetting a Tournament.
- Keep multiplayer Tournament progress within the current session without loading or overwriting offline saves.
- Add regression coverage for Tournament progression, reset validation, multiplayer save isolation and launcher locking.

## Changes in 0.3.17

- Include 4× MSAA in Original, Enhanced 2× and Enhanced 3× graphics settings to smooth polygon edges without another launcher option.
- Preserve front/back surfaces, software menu backgrounds, transparency and mirror clipping when resolving multisampled frames.
- Fall back to single-sample rendering if the graphics driver cannot provide 4× MSAA.
- Add GPU checks for actual four-sample buffers and antialiased edges at all three graphics levels.

## Changes in 0.3.15

- Honor the game's colour-key transparency commands across the shared renderer.
- Use the requested alpha comparison and threshold instead of a fixed transparency cutoff.
- Preserve transparency settings for queued geometry and keep rejected pixels from obscuring surfaces behind them.
- Correct RGB565 colour expansion so texture colours match their transparency keys.
- Add GPU transparency regression checks at 1×, 2× and 3× render scale.

## Changes in 0.3.14

- Remember the last offline race mode, track, car, and opponent setup on the main menu.
- Preserve tournament standings and knockout progress between game sessions; interrupted races restart from the beginning.
- Keep Tournament, Knockout, and Single Race sessions separately so changing modes preserves suspended events.
- Keep the current car and location when entering a mode with no saved session, rather than applying mode defaults.
- Store session progress atomically alongside the existing private game data and ignore damaged saves.

## Changes in 0.3.13

- Prevent a crash when pressing Tab during a race, including the starting countdown.
- Safely ignore the original screenshot shortcut while screenshot capture remains unsupported.
- Add a regression check for the Windows directory lookup used by the screenshot handler.

## Changes in 0.3.12

- Prevent a single left-stick movement from also generating an arrow key while the main menu polls the controller, which could skip a car or location.
- Keep fresh stick taps responsive and preserve the existing held-input repeat delay.
- Add regression checks for left and right holds across rendered frames.

## Changes in 0.3.11

- Restore the original in-game Yes/No confirmation when choosing Exit to System.
- Confirm or cancel with the controller or keyboard, without switching to a macOS dialog or using the mouse.
- Choosing No returns to the game; choosing Yes exits normally and returns to the launcher.

## Changes in 0.3.10

- Improve left-stick menu navigation with a lower activation threshold and a separate release threshold to avoid jitter and missed boundary inputs.
- Register fresh stick movements and A-button presses immediately instead of making them wait for the menu's held-input repeat delay.
- Keep keyboard and mouse polling from temporarily suppressing controller menu input.
- Add regression checks for rapid stick taps, repeated A presses, direction reversals, and threshold boundaries.

## Changes in 0.3.9

- Hide the mouse pointer while the fullscreen game has focus. Restore it when you switch away or return to windowed mode.

## Changes in 0.3.8

- Connect or reconnect a gamepad after launch and use the bindings already saved in your profile.
- Bind face buttons and analog triggers in the Controls menu. Each trigger can be assigned as a separate button.
- Use A to confirm menu selections. Other buttons are still available for racing and remapping.

## Changes in 0.3.7

- Keep in-game settings, saves, and replays in one shared folder per disc image across launcher updates.
- On first launch, copy the most recently modified game data for that disc into the shared folder and keep the older copies on disk.

## Changes in 0.3.6

- Add a saved **Skip intro on launch** option to bypass the EA intro movie when the game starts.

## Changes in 0.3.5

- Add a saved launcher option to disable the demo that starts when the main menu is idle.

## Changes in 0.3.4

- Fix keyboard text entry when saving a post-race time with a player name.

## Changes in 0.3.3

- Show the release version in the launcher title bar and the windowed game title.

## Changes in 0.3.2

- Accept CUE/BIN disc images in the launcher alongside ISO images. Select the CUE file, or a BIN with a matching CUE basename.
- Convert the data track privately, preserve track offsets, exclude following audio tracks, and remove the temporary ISO after preparation.
- Support MODE1 and MODE2 Form 1 data tracks; show clear errors for missing files, unsupported layouts, or malformed sectors.
- Keep the existing supported-game revision checks and ISO installation cache compatibility.

## Changes in 0.3.1

- Size windowed games relative to the current display’s usable height: Original 55%, Enhanced 2× 70%, and Enhanced 3× 85%.
- Preserve the selected aspect ratio, center the window, and limit its size to leave room for window borders and screen padding.
- Apply automatic sizing only when Fullscreen is unchecked. Fullscreen and Option–Return behavior remain unchanged.
- Verified locally on the development Mac; all 23 native graphics/shutdown checks and 12 Python checks pass.

## Changes in 0.3.0

- Add optional true widescreen races: extend the horizontal view while preserving the original focal scale and proportions. Keep menus and loading artwork at 4:3.
- Adapt race HUD panels, mirror, map, and countdown placement to the wider viewport.
- Clear the entire wide depth buffer before camera setup, fixing scenery disappearing at the old 4:3 edges.
- Launch the privately compiled game from its own local macOS app bundle and forward launcher activation to the running game.
- Use borderless fullscreen on the current desktop for reliable app switching. Hide the menu bar and Dock while the fullscreen game is active, and retain Option–Return toggling.
- Add projection, HUD-placement, full-width depth/geometry, and private app-bundle regression checks. No game material is used by CI.

Widescreen is opt-in and tested locally in single-player on the development Mac.
Other displays, ultrawide setups, arbitrary live aspect-ratio changes, and split-screen remain unverified.

## Changes in 0.2.2

- Remove visible tile seams from loading and menu artwork, and the horizontal sky seam during races, confirmed at Enhanced 3×.
- Honor the game's S/T texture-clamping settings independently and preserve them in queued geometry. Retain wrapping for textures that request it.
- Sample atlas texel centers to prevent neighboring textures bleeding into edge pixels.
- Add texture-edge regression checks at Original, Enhanced 2×, and Enhanced 3×, plus a wrapping check at 3×.

## Changes in 0.2.1

- Use the original icon from the user’s ISO for the launcher header and both running apps’ Dock icons. Keep game artwork in the private installation cache.
- Draw a separate fallback icon during packaging for Finder and before disc import.
- Correct legacy icon opacity while retaining transparent backgrounds, and add conversion regression tests.
- Audit packaged artwork to reject original disc icons and unexpected image files.

## Changes in 0.2.0

- Add Original, Enhanced 2×, and Enhanced 3× rendering choices to the launcher. Enhanced modes render geometry at higher resolution while retaining logical game coordinates and original artwork.
- Add a remembered Fullscreen setting, Retina-resolution window output, and Option–Return to toggle fullscreen during play.
- Restore game focus after entering or leaving fullscreen, including the initial macOS transition.
- Preserve 4:3 proportions, HUD layout, and scaled mirror clipping. Keep software backgrounds aligned with high-resolution render targets.
- Add 2× and 3× GPU checks for actual framebuffer dimensions, palettes, depth ordering, software backgrounds, and clipping.

## Changes in 0.1.6

- Improve keyboard selection responsiveness in the main menu by waking the main-thread pump immediately when graphics work is queued.
- Retain queued callbacks until they have fully returned, including during shutdown.
- Keep timed event polling while idle and preserve the shutdown pump until worker resource destruction completes.
- Extend the dispatch regression with 400 sequential main-thread callbacks. Local dispatch-only measurements improved from approximately 511 ms to 3 ms; this is not a game frame-rate benchmark.

## Changes in 0.1.4

- Fix flickering and disappearing car panels by honoring the game's W-buffer depth mode, which uses reciprocal W rather than the unused Z-depth field.
- Use a 24-bit host depth buffer and preserve disabled, Z-buffer, and W-buffer state across queued draw batches.
- Add overlapping-surface regressions in both W-depth draw orders and a separate Z-depth check. Existing palette, mirror, background, frame-buffer, texture-ordering, and shutdown tests remain enabled.

## Changes in 0.1.3

- Restore car paint colors with palette lookup during rendering, including palettes uploaded after their indexed textures.
- Fix the blue main view at race start by honoring the rear-view mirror's clip rectangle for clears and drawing.
- Keep the displayed and next-frame buffers separate, and apply staged CPU backgrounds before early geometry submissions.
- Add graphics regressions for late palette updates, mirror clipping on both axes, background uploads, and frame-buffer isolation. These tests contain no game material.

## Changes in 0.1.2

- Fix corrupted Audio, Controls, and Graphics options screens by preserving draw order when textures are replaced within a frame.
- Restore the startup loading logo, which was affected by the same texture-ordering issue (confirmed in local testing).
- Add a GPU regression test that renders two colors through a reused texture address; release builds run it without any game files.

## Changes in 0.1.1

- The game takes focus when launched; the launcher hides until the game closes.
- Exit to System uses a native confirmation to avoid the initial menu's frozen, dark confirmation screen. Cancel keeps playing; Quit follows the game's normal shutdown and returns to the launcher.

## Changes in 0.1.0

- Initial native Apple Silicon launcher for the 3dfx-accelerated game, with private preparation and caching from a user-provided ISO.
