# Planned changes

This page lists the changes being prepared for the version after 1.3-beta. They are not in a release yet, and anything here can still change. For the app itself, how to install it and the current version, go to the [main page](https://github.com/deathbygin/2009scape-3ds/tree/main).

| Change | Kind | Status |
| --- | --- | --- |
| [Land loads before you reach it](#land-loads-before-you-reach-it) | Improvement | Finished and tried on a New 3DS XL |
| [View distance of 25](#view-distance-of-25) | Improvement | Finished and tried on a New 3DS XL |
| [Less stuttering while land loads](#less-stuttering-while-land-loads) | Improvement | Finished and tried on a New 3DS XL |
| [Changed scenery going back](#changed-scenery-going-back) | Bug fix | Finished, tested in an emulator |
| [Heads and symbols](#heads-and-symbols) | Bug fix | Finished, flicker fix tried on a New 3DS XL |
| [Old 3DS version](#old-3ds-version) | Separate build | In progress, no date |

## Improvements

### Land loads before you reach it

In 1.3-beta, you can run right up to the edge of the land before the next part appears. The app only starts on the next part when the server says you have moved to a new area, and by then there is often too little time left.

Now it starts much earlier, and loads more of the land in the direction you are going.

This was measured in an emulator by running west through the same place with both versions, at a view distance of 20 and with each part of the map taking 8 seconds to load, about as slow as it gets on a real 3DS:

| | 1.3-beta | Next version |
| --- | --- | --- |
| Time with land missing from view | 44% | 0% |

You may still see land missing for a moment if you keep turning back and forth, or if you are already running when a teleport finishes. In the most crowded places, the game may still pause to load, because two parts of the map don't always fit in memory there.

### View distance of 25

The view distance now starts at 25 tiles instead of 20. If you have already chosen one on the Graphics page, the app keeps your choice.

### Less stuttering while land loads

Getting the next part of the map ready caused short hitches while you walked or ran. That work is now lighter and spread over many frames. Measured on a New 3DS XL:

| | Before | Next version |
| --- | --- | --- |
| Adding one changed object, such as a door or a tree | 17 to 19 ms | 1 to 2 ms |
| Making room for the next part of the map | about 100 ms | about 3 ms |

## Bug fixes

### Changed scenery going back

Scenery that had changed while you were nearby, such as an open door or a cut-down tree, could go back to how it was when the next part of the map loaded. Now the app remembers these changes.

### Heads and symbols

Some heads in conversations were drawn too large and cut off. Symbols and circles on the ground could flicker, and the symbol in Sergeant Damien's drill did not appear.

## Planned

### Old 3DS version

A separate build for the original 3DS and 2DS, which have less memory and a slower processor. It started with [a contribution by Nookitlicious](https://github.com/deathbygin/2009scape-3ds/pull/1). A steady frame rate comes first, so it will have fewer features than the New 3DS version. It has no release date and may not be part of the next version.

## Before the release

- [x] Try the new land loading on a real New 3DS
- [ ] Version number and in-app update log

Have an idea or found a problem? Press App Feedback on the Settings tab, or post it on the [Issues page](https://github.com/deathbygin/2009scape-3ds/issues).

## Already released

App Feedback, the Status Bar plugin, the app log, smoother performance and the fix for disappearing ground items came out in 1.3-beta. See the [Releases page](https://github.com/deathbygin/2009scape-3ds/releases).
