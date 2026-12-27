/*
 * Smallest possible "kernel" for the S9+: proves ABL hands control to our
 * code. Paints the continuous-splash framebuffer (still being scanned out
 * by the display controller) and then sits in a WFE loop.
 *
 * Red that stays      -> we run, nothing resets us; U-Boot itself is the problem
 * Red, then reboot    -> ABL leaves a watchdog armed
 * No red              -> ABL never jumps here (or not with this layout)
 */

#define FB_BASE		0x9d400000
#define FB_SIZE		(1440 * 2960 * 4)
#define RED		0xffff0000	/* a8r8g8b8 */

	.section .text
	.globl	_start
_start:
	/* arm64 Image header, see Documentation/arch/arm64/booting.rst */
	b	entry			/* code0 */
	.long	0			/* code1 */
	.quad	0			/* text_offset */
	.quad	_end - _start		/* image_size */
	.quad	0xa			/* flags: LE, 4K pages, place anywhere */
	.quad	0, 0, 0			/* res2-4 */
	.ascii	"ARM\x64"		/* magic */
	.long	0			/* res5 */

entry:
	ldr	x1, =FB_BASE
	ldr	x2, =FB_SIZE
	ldr	w3, =RED
1:	str	w3, [x1], #4
	subs	x2, x2, #4
	b.ne	1b
	dsb	sy

2:	wfe
	b	2b

	.ltorg
_end:
