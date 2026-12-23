# Rabbittus Text's test data

- `rbttext_test_a.ttf`, `rbttext_test_b.ttf`: written by `rbttext_tests
  --write-fonts`, from tables the test builds itself.
- `rbttext_variable_abc.ttf`: Roboto's variable font cut to "a", "b" and
  "c" (weight and width axes), as HarfBuzz's tests ship it
  (`test/api/fonts/Roboto-Variable.abc.ttf`). Roboto is © Google, under
  the Apache License 2.0.
- `rbttext_test_edges.ttf`: the edges font (card A106), written by
  `rbttext_tests --write-fonts`, as the two above.
- `rbttext_varc_edges.ttf`: a VARC glyph of 4,000 references to a glyf
  leaf of 1,000 edges, written by `make_varc_edges.py` beside it with
  fontTools 4.61.1 (its command in its docstring).
- Card A111's fonts, each from outlines, colours and bitmaps its script
  makes itself (no other font's data in them), the same bytes each run:
  - `rbttext_test_cff.otf`, `rbttext_test_cff2.otf`,
    `rbttext_test_color.ttf` and `rbttext_test_cbdt.ttf`: written by
    `python -I make_outline_fonts.py .`;
  - `rbttext_varc_budget.ttf`, `rbttext_varc_huge.ttf` and
    `rbttext_varc_leaves.ttf`: written by
    `python -I make_varc_budget.py .`.

  Both ran 2026-12-23 under Python 3.14.4 in a fresh virtual environment
  holding fontTools 4.61.1 alone (MIT; used to make them, not shipped),
  installed with `--no-cache-dir --only-binary=:all:` from
  `fonttools-4.61.1-cp314-cp314-manylinux1_x86_64.manylinux2014_x86_64.manylinux_2_17_x86_64.manylinux_2_5_x86_64.whl`,
  SHA-256 `fa646ecec9528bef693415c79a86e733c70a4965dd938e9a226b0fc64c9d2e6c`.
- Card A112's fonts (the subset tests'), each from outlines its script
  makes itself (no other font's data in them), the same bytes each run:
  `rbttext_subset_cid.otf`, `rbttext_subset_cff.otf`,
  `rbttext_subset_cff_ops.otf`, `rbttext_subset_cff_bombs.otf`,
  `rbttext_subset_cff_bound.otf`, `rbttext_subset_cff_seac.otf`,
  `rbttext_subset_cff2_var.otf`, `rbttext_subset_glyf.ttf` and
  `rbttext_subset_glyf_cff.ttf`: written by
  `python -I make_subset_fonts.py .` (what each holds in its docstring).
  The byte patches fontTools can't write are the script's own, each named
  there: the CID font's 12 63 over its Font DICT 1's Weight, the ops font's
  12 63 and 22 over its Top and Private DICTs' bytes, the glyf font's
  marker bytes after B's and C's records and X's component id past the
  glyph count. It ran 2026-12-23 under Python 3.14.4 in a fresh virtual
  environment holding fontTools 4.61.1 alone, from the same wheel as card
  A111's above (the same name and SHA-256), installed the same way.
- The subset tests' other fonts (`fsType`, OS/2 and `post` variants, the
  64- and 65-deep composites, the flags repeated past a glyph's last point)
  are built by `rbttext_tests.c` itself from
  font A's tables, and written by its `--write-fonts`. Of those, only
  `rbttext_subset_deep_64.ttf` and `rbttext_subset_deep_65.ttf` are kept
  here (the allocfail test and the bench read them), with
  `rbttext_test_ab.ttc`, the collection of the first two (the bits test's).
