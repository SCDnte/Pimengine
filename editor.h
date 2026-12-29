/*
 * editor.h -- in-game map editor (top-down view, mouse driven).
 *
 * It is just another object: create an instance of obj_editor and it takes
 * over the screen (see main.c: F2 toggles between editor and game).
 * It edits g_map directly and saves/loads the text map format of map.h.
 */
#ifndef EDITOR_H
#define EDITOR_H

#include "game.h"

extern const object_def obj_editor;

void        editor_set_path(const char *path);   /* file used by F5 (save) / F9 (reload) */
const char *editor_get_path(void);

#endif
