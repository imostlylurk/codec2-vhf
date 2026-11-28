/* Minimal CSky entry: set the stack pointer, call main, spin. */
	.text
	.global _start
_start:
	lrw	r14, __stack_top
	bsr	main
1:	br	1b
