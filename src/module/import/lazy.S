/* Primera llamada a cualquier SDL_*: el stub llega aquí con r11 = &puntero de la función, r12 = nombre (cadena).
 * Se guardan los registros de argumentos, se resuelve toda la tabla una vez y se salta a la función real. */
	.section .text.sdl3_import_lazy,"ax",@progbits
	.globl sdl3_import_lazy
	.type sdl3_import_lazy,@function
sdl3_import_lazy:
	stwu 1,-176(1)
	mflr 0
	stw 0,180(1)
	stw 3,8(1)
	stw 4,12(1)
	stw 5,16(1)
	stw 6,20(1)
	stw 7,24(1)
	stw 8,28(1)
	stw 9,32(1)
	stw 10,36(1)
	stw 11,40(1)
	stw 12,44(1)
	mfcr 0
	stw 0,48(1)
	stfd 1,56(1)
	stfd 2,64(1)
	stfd 3,72(1)
	stfd 4,80(1)
	stfd 5,88(1)
	stfd 6,96(1)
	stfd 7,104(1)
	stfd 8,112(1)
	lwz 0,0(11)
	stw 0,52(1)          /* puntero original (= este mismo stub) */
	bl sdl3_import_resolve_all
	lwz 11,40(1)
	lwz 3,44(1)          /* nombre */
	lwz 12,0(11)         /* destino ya resuelto */
	lwz 0,52(1)
	cmpw 12,0
	bne 1f               /* cambió: la función existe */
	bl sdl3_import_missing   /* no vuelve */
1:
	lwz 0,48(1)
	mtcrf 0xff,0
	lfd 1,56(1)
	lfd 2,64(1)
	lfd 3,72(1)
	lfd 4,80(1)
	lfd 5,88(1)
	lfd 6,96(1)
	lfd 7,104(1)
	lfd 8,112(1)
	lwz 3,8(1)
	lwz 4,12(1)
	lwz 5,16(1)
	lwz 6,20(1)
	lwz 7,24(1)
	lwz 8,28(1)
	lwz 9,32(1)
	lwz 10,36(1)
	lwz 0,180(1)
	mtlr 0
	addi 1,1,176
	mtctr 12
	bctr
	.size sdl3_import_lazy,.-sdl3_import_lazy
