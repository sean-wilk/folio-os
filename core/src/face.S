.section .rodata
.balign 4
.global folio_font
.global folio_font_end
folio_font:
.incbin "folio.ttf"
folio_font_end:
#if FOLIO_DAILY
.balign 4
.global folio_serif
.global folio_serif_end
folio_serif:
.incbin "brief.ttf"
folio_serif_end:
#endif
