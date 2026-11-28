.text
.global _start
_start:
	lrw	r14, 0x00F00000
	bsr	tiny_main
1:	br 1b
