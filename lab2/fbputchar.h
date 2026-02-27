#ifndef _FBPUTCHAR_H
#define _FBPUTCHAR_H

#include <linux/fb.h>

#define FBOPEN_DEV -1          /* Couldn't open the device */
#define FBOPEN_FSCREENINFO -2  /* Couldn't read the fixed info */
#define FBOPEN_VSCREENINFO -3  /* Couldn't read the variable info */
#define FBOPEN_MMAP -4         /* Couldn't mmap the framebuffer memory */
#define FBOPEN_BPP -5          /* Unexpected bits-per-pixel */

extern struct fb_var_screeninfo fb_vinfo;
extern struct fb_fix_screeninfo fb_finfo;
extern unsigned char *framebuffer;

extern int fbopen(void);
extern void fbputchar(char, int, int);
extern void fbputs(const char *, int, int);
extern void fbclearscreen(void);
extern void fbclearrow(int row);
extern void fbdrawline(int row);
extern void fbscrollup(int top_row, int bottom_row);

#endif
