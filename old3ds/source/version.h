// The one place for the version. The Makefile and cia/build.sh read it from here, and it is what the updater compares
// with the tag of the newest release on GitHub: change it before a release, and give the release the same tag with a v.
// The Old 3DS version counts by itself, and the "-o3d" at the end is how the updater knows its releases from the others.
#define APP_VERSION "1.0-beta-o3d"
