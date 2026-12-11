/*
 * Photo Splat VR's PS VR2 library (third_party/hmd2, unchanged), compiled only into an app whose profile defines
 * STATION_VR (RedStation): every file under src/ is built for every app, so the others get an empty file.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
extern "C"
{
#include "../../SwanStationPS5.h"
}
#if defined(STATION_VR)
#include "../../../third_party/hmd2/hmd2.cpp"
#endif
