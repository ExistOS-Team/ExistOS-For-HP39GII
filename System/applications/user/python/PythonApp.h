#pragma once

class UI_Display;
enum PythonExit { PY_BACK, PY_HOME, PY_CALC, PY_FILES, PY_SHUTDOWN };
bool IsPythonFile(const char *name);
// A non-null path opens a preview from Files. Never executes on launch.
int RunPythonApp(UI_Display *display, const char *path = nullptr);

bool PythonHotHasUnsaved();
