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
