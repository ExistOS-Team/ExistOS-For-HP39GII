#pragma once

class UI_Display;
enum SurfaceExit { SURFACE_HOME, SURFACE_CALC, SURFACE_SHUTDOWN, SURFACE_HISTORY, SURFACE_INVALID, SURFACE_NO_MEMORY, SURFACE_ANGLE, SURFACE_NO_POINTS };
int RunSurfaceApp(UI_Display *display);
// Isolated, transient viewer: never borrows or changes the separately parked desktop scene.
int RunHistorySurface(UI_Display *display,const char *completeResult,bool calcDegrees);
