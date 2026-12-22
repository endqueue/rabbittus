/*
 * rbttext_working_memory_draft.h - Rabbittus Text: the working memory a
 * glyph's generation takes, stated (card A109, decided c 2026-12-22).
 *
 * APPROVED by the user 2026-12-22, version 1. Text only: no declaration,
 * layout, behaviour or ABI changes, so no test. It goes in
 * include/text/rbttext.h.
 *
 * Why: src/text/rbttext_atlas.cpp generates into a four-channel float
 * field (16 bytes a pixel), and msdfgen's error correction, on by default,
 * makes a byte a pixel more (msdf-error-correction.cpp:16-18), beside the
 * caller's 4 bytes a pixel. At the 16384-pixel side the caller's buffer is
 * 1 GiB and these 4.25 GiB, and nothing said so.
 *
 * [CHANGED] RBTTEXT_GLYPH_GENERATE_DESC's comment, a paragraph at its end:
 *
 * Generating an image takes working memory beside the caller's pixels: 17
 * bytes for each of its pixels, over four times the image itself, and what
 * the outline's edges take. It is allocated by the call and freed before the
 * call returns, once for each call running at a time. An image of 64 by 64
 * pixels takes 68 KiB, one of 16384 by 16384 takes 4.25 GiB. Asking for the
 * size alone (NULL pixels) takes the edges' only.
 *
 * [CHANGED] RBTTEXT_ATLAS_DESC::pixels_per_em, a sentence at its end:
 *
 * rbttext_atlas_add_layout() takes the same working memory for each glyph
 * it generates, one glyph at a time (RBTTEXT_GLYPH_GENERATE_DESC).
 */
