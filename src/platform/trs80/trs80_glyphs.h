#ifndef TRS80_GLYPHS_H
#define TRS80_GLYPHS_H

/* Model 4 block graphics: 0x80 + a 2x3 cell bitmap, bit 0 top-left, 1 top-right, 2 middle-left,
 * 3 middle-right, 4 bottom-left, 5 bottom-right. @VDCTL B=2 stores them to video RAM as-is. */
#define GFX_RULE_TOP  ((char) 0x83)   /* top third: the rule under the tab bar */
#define GFX_RULE_MID  ((char) 0x8C)   /* middle third: the rule above the info rows */
#define GFX_VLINE     ((char) 0x95)   /* left column: the pane divider */
#define GFX_TEE_DOWN  ((char) 0x97)   /* GFX_RULE_TOP with GFX_VLINE leaving downwards */
#define GFX_TEE_UP    ((char) 0x8D)   /* GFX_RULE_MID with GFX_VLINE arriving from above */
#define GFX_TAB_LEFT  ((char) 0xAA)   /* right column: left side of the active tab */
#define GFX_TAB_RIGHT ((char) 0x95)   /* left column: right side of the active tab */

/* The splash frame: one-third-thick lines on the side of each cell that faces the logo. */
#define GFX_BOX_TOP    ((char) 0xB0)  /* bottom third */
#define GFX_BOX_BOTTOM ((char) 0x83)  /* top third */
#define GFX_BOX_LEFT   ((char) 0xAA)  /* right column */
#define GFX_BOX_RIGHT  ((char) 0x95)  /* left column */
#define GFX_BOX_TL     ((char) 0xA0)  /* bottom-right */
#define GFX_BOX_TR     ((char) 0x90)  /* bottom-left */
#define GFX_BOX_BL     ((char) 0x82)  /* top-right */
#define GFX_BOX_BR     ((char) 0x81)  /* top-left */

#endif
