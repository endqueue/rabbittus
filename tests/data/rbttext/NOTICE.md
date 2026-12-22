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
