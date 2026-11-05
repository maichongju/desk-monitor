/* What this binary is, for the first lines of the log: build type and compiler. Header only, shared by the
 * simulator and the firmware. The version number is in version.h. */
#ifndef BUILDINFO_H
#define BUILDINFO_H

#ifdef DASH_DEV_BUILD
#define DASH_BUILD_TYPE "developer"   /* has the Developer page and its statistics */
#else
#define DASH_BUILD_TYPE "release"
#endif

#ifdef __VERSION__
#define DASH_COMPILER __VERSION__
#else
#define DASH_COMPILER "unknown compiler"
#endif

#endif
