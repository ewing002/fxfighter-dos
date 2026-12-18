/* A port feliratai a kép fölött (FPS, rövid üzenetek), a rendszer betűtípusával. Lásd overlay.c. */
#pragma once
extern int ov_fps;                       /* options.cfg fps=1, Ctrl+F11: képkocka/mp a bal alsó sarokban */
void ov_show(const char *msg);           /* rövid üzenet (kb. 2 mp) */
void ov_show_long(const char *msg, int ms);
void ov_draw(int w, int h);              /* minden kép végén, a csere előtt */
