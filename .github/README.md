# Planned changes

This page lists the changes being prepared for the version after 1.3.2-beta. They are not in a release yet, and anything here can still change. For the app itself, how to install it and the current version, go to the [main page](https://github.com/deathbygin/2009scape-3ds/tree/main).

| Change | Kind | Status |
| --- | --- | --- |
| [Drag scrolling](#drag-scrolling) | New setting | Finished and tried on a New 3DS XL |
| [Prayer and attack style tooltips](#prayer-and-attack-style-tooltips) | New feature | Finished and tried on a New 3DS XL |
| [Cancel closes windows](#cancel-closes-windows) | Improvement | Finished and tried on a New 3DS XL |
| [Cursor speed](#cursor-speed) | New setting | Finished and tried on a New 3DS XL |
| [FPS limit](#fps-limit) | New setting | Finished and tried on a New 3DS XL |
| [Map loading fixes](#map-loading-fixes) | Bug fix | Finished and tried on a New 3DS XL |
| [Magic tab and stopped animations](#magic-tab-and-stopped-animations) | Bug fix | Finished and tried on a New 3DS XL |
| [Tab order with Rightpaw](#tab-order-with-rightpaw) | Bug fix | Finished and tried on a New 3DS XL |
| [Old 3DS version](#old-3ds-version) | Separate build | In progress, no date |

## New features and improvements

### Drag scrolling

The Controls page has a new switch called Drag scrolling. With it on and the game on the bottom screen, drag the stylus over the game to turn and tilt the camera. Taps and long presses work as before. It is off unless you turn it on.

### Prayer and attack style tooltips

Hold the stylus on a prayer or a button on the Combat tab to see what it does. With the screens swapped, rest the cursor on it instead. Holding never presses the button. To make that possible, the buttons on the Combat tab now act when you lift the stylus, not when you touch the screen.

### Cancel closes windows

The Cancel button (B, unless you changed it) now closes the open window, such as the bank or a shop, just like its Close button. If a menu is open, or you have chosen a spell or an item, it cancels that first. Press it again to close the window. In a trade or a duel, it declines. Conversations that are waiting for your answer stay open.

### Cursor speed

The Controls page has a new slider for the speed of the cursor, from 10% to 100%. It starts at 65%, which is the old speed at 40 FPS. The cursor also moves at the same speed at any frame rate now. Before, it slowed down whenever the game did.

### FPS limit

The Graphics page has a new setting that limits the frame rate to any number from 10 to 60. It is off unless you turn it on.

## Bug fixes

### Map loading fixes

These came from a report of the top screen turning white at the Grand Exchange. We ran into an empty top screen there too, and the cause was that the app ran short of memory for the map.

- After many map changes, building the next map could fail even with enough memory free, because the free memory was in pieces that were too small. The map builder now reserves its memory once when the app starts.
- The most crowded maps, such as Varrock with the Grand Exchange, could use up all of the memory. Building one now takes about 8 MB less, and everything looks the same as before.
- Turning around near the edge of the loaded land could start the same map over again. The app now finishes the one it is building.
- If a map could not be built, the screen stayed empty until you entered another area. The app now tries again every 5 seconds.
- After a short teleport while the next map was loading, the ground could be missing for a few seconds. If no map that covers you is on its way, one now loads straight away.
- If nothing of the world is drawn for 2 seconds, the app writes the details to its log and builds the map again.

If your screen still turns white, please send a report with the log.

### Magic tab and stopped animations

- Opening the Magic tab froze the game for a moment. It unpacked the same game data again for every spell. That data is now kept in memory once it has been read.
- After a freeze like that, your character could stand still for about 9 seconds while mining. The mining itself went on, and only the animation stopped. The server asks for the animation again just as the last one ends, and the app ignored that if it had fallen slightly behind. It now plays the animation again. This helps with other long actions too.

### Tab order with Rightpaw

L and R now go through the tabs in the order you see them. With Rightpaw, Chat comes between the top row and the bottom row. Before, it always came last, which is only right for Leftpaw.

## Planned

### Old 3DS version

A separate build for the original 3DS and 2DS, which have less memory and a slower processor. It started with [a contribution by Nookitlicious](https://github.com/deathbygin/2009scape-3ds/pull/1). A steady frame rate comes first, so it will have fewer features than the New 3DS version. It has no release date and may not be part of the next version.

Have an idea or found a problem? Press App Feedback on the Settings tab, or post it on the [Issues page](https://github.com/deathbygin/2009scape-3ds/issues).

## Already released

- **1.3.2-beta:** fixes for animations that stopped, missing tiles on the Lumbridge bridge, and the rat pen on Tutorial Island
- **1.3.1-beta:** less stuttering while land loads, land that loads before you reach it, a view distance of 25, and fixes for changed scenery, heads in conversations and flickering ground symbols
- **1.3-beta:** App Feedback, the Status Bar plugin, the app log, smoother performance and the fix for disappearing ground items

See the [Releases page](https://github.com/deathbygin/2009scape-3ds/releases).
