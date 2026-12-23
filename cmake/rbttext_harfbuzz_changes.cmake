# rbttext_harfbuzz_changes.cmake - the changed copy of HarfBuzz's src/ that
# rbttext_harfbuzz compiles (card A112; CONVENTIONS.md, "Code layout and
# structure", vendored files). The fetched tree is never edited: at configure
# its src/ is copied into the build directory and nine changes are made to the
# copy, each named below. Configure fails where a change's expected text isn't
# found, so a new pin can't drop one silently. A reconfigure gives the same
# tree: the unchanged files are copied only where their timestamps differ, the
# eight changed ones written only where their text differs.
#
# The changes keep HarfBuzz's subsetter (hb_subset_or_fail()) from writing
# bytes of the source that no reader of a subset needs, and keep a flattened
# CFF charstring within the bound rbttext_face_write_subset() sums first
# (src/text/rbttext_subset.cpp); changes 5 and 6 keep the library without a
# writable static of the subsetter's, change 7 keeps an accented glyph's two
# parts, change 8 keeps two threads from writing one global, and change 9
# keeps a glyph the drawing reads. Shaping and drawing read none of the code
# changed but change 8's, which draws the same. HarfBuzz's licence (MIT, the "Old MIT" form in its COPYING) asks
# that its copyright and permission notice stay with every copy: the copied
# files keep theirs, and COPYING is copied beside them.
#
#   1. CompositeGlyph::trim_padding() (OT/glyf/CompositeGlyph.hh): a
#      composite ends at the end of its last component record, and of its
#      instructions where it has them, not at the end of its loca range; one
#      with no record that fits is written empty.
#   2. hb-subset-cff1.cc: PostScript (12 21) is never written from the Top
#      DICT, and its string is given no new SID, so it stays out of the String
#      INDEX. (A Font DICT's goes by change 3.)
#   3. hb-subset-cff1.cc: the Top, Private and Font DICT serialisers write only
#      the operators the CFF specification (Adobe TN 5176, tables 9, 10 and
#      23) defines for that DICT, where copy_opstr() copied any; a Font DICT
#      keeps FontName, FontMatrix and Private only.
#   4. hb-subset-cff1.cc and hb-subset-cff-common.hh: the charstring flattener
#      holds a moveto back until a segment follows it; one followed by another
#      moveto is merged into it (deltas summed), one followed by endchar is
#      dropped. A width the first carried is written where it was, before the
#      next operator that may carry one, so a glyph's moves are at most its
#      contours. A merged delta past Type 2's range is clamped, as HarfBuzz
#      writes every number.
#   5. hb-subset.cc: known_tables, a list only read, is const.
#   6. hb-subset.cc and hb-subset-accelerator.hh:
#      _hb_subset_accelerator_user_data_key, used only for its address, is
#      const; the user-data calls take a pointer they never write through.
#   7. hb-ot-cff1-table.cc: a kept glyph's seac (an endchar naming a base and
#      an accent) is looked for by interpreting its charstring, as its drawing
#      does, never ruled out from the charstring's last byte: an endchar may
#      lie in a subroutine, or have bytes after it that nothing reads.
#   8. hb-ot-cff2-table.hh and hb-subset-cff1.cc: neither asks HarfBuzz for its
#      Crap object, one global it fills with zeros at each request: a CFF2
#      face's first draw compared a Font DICT's address with it (the list's own
#      failure flag says the same), and each CFF subset indexed the empty list
#      of local subroutines (its length is asked first). Two threads would
#      write it at once.
#   9. OT/glyf/SimpleGlyph.hh: a simple glyph whose last flag repeats past its
#      last point is kept, the repeat counted to that point as the drawing
#      counts it, where trim_padding() wrote the glyph empty.

function(rbttext_harfbuzz_change _var _name _old _new)
    string(FIND "${${_var}}" "${_old}" _at)
    if (_at EQUAL -1)
        message(FATAL_ERROR "HarfBuzz changed: rabbittus' change ${_name} no longer applies "
                "(cmake/rbttext_harfbuzz_changes.cmake)")
    endif ()
    string(FIND "${${_var}}" "${_old}" _last REVERSE)
    if (NOT _last EQUAL _at)
        message(FATAL_ERROR "HarfBuzz changed: rabbittus' change ${_name} would apply in more than one place "
                "(cmake/rbttext_harfbuzz_changes.cmake)")
    endif ()
    string(REPLACE "${_old}" "${_new}" _text "${${_var}}")
    set(${_var} "${_text}" PARENT_SCOPE)
endfunction()

# Writes a changed file only where its text differs, so a reconfigure leaves
# its timestamp, and what is built from it, as they were.
function(rbttext_harfbuzz_write _path _text)
    file(WRITE "${_path}.rbttext_new" "${_text}")
    file(COPY_FILE "${_path}.rbttext_new" "${_path}" ONLY_IF_DIFFERENT)
    file(REMOVE "${_path}.rbttext_new")
endfunction()

# Writes the changed copy of <_source>/src into <_dest> (its own src/).
function(rbttext_harfbuzz_changed_copy _source _dest)
    file(COPY "${_source}/src/" DESTINATION "${_dest}"
            PATTERN "CompositeGlyph.hh" EXCLUDE
            PATTERN "hb-subset-cff1.cc" EXCLUDE
            PATTERN "hb-subset-cff-common.hh" EXCLUDE
            PATTERN "hb-subset.cc" EXCLUDE
            PATTERN "hb-subset-accelerator.hh" EXCLUDE
            PATTERN "hb-ot-cff1-table.cc" EXCLUDE
            PATTERN "hb-ot-cff2-table.hh" EXCLUDE
            PATTERN "SimpleGlyph.hh" EXCLUDE)
    file(COPY "${_source}/COPYING" DESTINATION "${_dest}")

    # Change 1.
    file(READ "${_source}/src/OT/glyf/CompositeGlyph.hh" _glyph)
    rbttext_harfbuzz_change(_glyph 1
            "  /* Trimming for composites not implemented.
   * If removing hints it falls out of that. */
  const hb_bytes_t trim_padding () const { return bytes; }"
            "  /* rabbittus, change 1: a composite ends at the end of its last component
   * record, and of its instructions where it has them, so no byte after them
   * reaches a subset. With no record that fits, empty, as SimpleGlyph's
   * trim_padding() has a glyph cut short: neither draws. */
  const hb_bytes_t trim_padding () const
  {
    const CompositeGlyphRecord *last = nullptr;
    for (auto &item : iter ())
      last = &item;
    if (unlikely (!last))
      return hb_bytes_t ();
    unsigned int end = (const char *) last - &bytes + last->get_size (extended);
    if (unlikely (end > bytes.length)) return bytes;
    if (last->has_instructions ())
    {
      if (end + 2 > bytes.length) return bytes.sub_array (0, end);
      unsigned int count = StructAtOffset<HBUINT16> (&bytes, end);
      end = hb_min (bytes.length, end + 2 + count);
    }
    return bytes.sub_array (0, end);
  }")

    file(READ "${_source}/src/hb-subset-cff1.cc" _cff1)
    # Change 2: the Top DICT's PostScript, and its SID.
    rbttext_harfbuzz_change(_cff1 2a
            "      case OpCode_Weight:
      case OpCode_PostScript:
      case OpCode_BaseFontName:"
            "      case OpCode_Weight:
      case OpCode_BaseFontName:")
    rbttext_harfbuzz_change(_cff1 2b
            "      case OpCode_version:
      case OpCode_Notice:"
            "      case OpCode_PostScript: /* rabbittus, change 2: a program of the source, never written */
\treturn_trace (true);

      case OpCode_version:
      case OpCode_Notice:")
    rbttext_harfbuzz_change(_cff1 2c
            "      if (sid != CFF_UNDEF_SID)
      {
\ttopDictModSIDs[i] = sidmap.add (sid);"
            "      if (sid != CFF_UNDEF_SID && i != name_dict_values_t::postscript) /* rabbittus, change 2 */
      {
\ttopDictModSIDs[i] = sidmap.add (sid);")
    # Change 3: each DICT's own operators only.
    rbttext_harfbuzz_change(_cff1 3a
            "      fall_back:
      default:
\treturn_trace (cff_top_dict_op_serializer_t<cff1_top_dict_val_t>::serialize (c, opstr, mod.info));
    }
    return_trace (true);
  }
"
            "      fall_back:
      default:
\tif (!is_top_dict_op (op)) /* rabbittus, change 3 */
\t  return_trace (true);
\treturn_trace (cff_top_dict_op_serializer_t<cff1_top_dict_val_t>::serialize (c, opstr, mod.info));
    }
    return_trace (true);
  }

  /* rabbittus, change 3: the operators TN 5176 defines for a Top DICT
   * (table 9) and a CIDFont's (table 10). */
  static bool is_top_dict_op (op_code_t op)
  {
    switch (op)
    {
      case OpCode_version: case OpCode_Notice: case OpCode_Copyright: case OpCode_FullName:
      case OpCode_FamilyName: case OpCode_Weight: case OpCode_isFixedPitch: case OpCode_ItalicAngle:
      case OpCode_UnderlinePosition: case OpCode_UnderlineThickness: case OpCode_PaintType:
      case OpCode_CharstringType: case OpCode_FontMatrix: case OpCode_UniqueID: case OpCode_FontBBox:
      case OpCode_StrokeWidth: case OpCode_XUID: case OpCode_charset: case OpCode_Encoding:
      case OpCode_CharStrings: case OpCode_Private: case OpCode_SyntheticBase: case OpCode_PostScript:
      case OpCode_BaseFontName: case OpCode_BaseFontBlend: case OpCode_ROS: case OpCode_CIDFontVersion:
      case OpCode_CIDFontRevision: case OpCode_CIDFontType: case OpCode_CIDCount: case OpCode_UIDBase:
      case OpCode_FDArray: case OpCode_FDSelect: case OpCode_FontName:
\treturn true;
      default:
\treturn false;
    }
  }
")
    rbttext_harfbuzz_change(_cff1 3b
            "    if (opstr.op == OpCode_FontName)
      return_trace (FontDict::serialize_int2_op (c, opstr.op, mod.fontName));
    else
      return_trace (SUPER::serialize (c, opstr, mod.privateDictInfo));"
            "    if (opstr.op == OpCode_FontName)
      return_trace (FontDict::serialize_int2_op (c, opstr.op, mod.fontName));
    else if (opstr.op != OpCode_FontMatrix && opstr.op != OpCode_Private) /* rabbittus, change 3 */
      return_trace (true);
    else
      return_trace (SUPER::serialize (c, opstr, mod.privateDictInfo));")
    rbttext_harfbuzz_change(_cff1 3c
            "    if (drop_hints && dict_opset_t::is_hint_op (opstr.op))
      return_trace (true);

    if (opstr.op == OpCode_Subrs)"
            "    if (drop_hints && dict_opset_t::is_hint_op (opstr.op))
      return_trace (true);

    if (!is_private_dict_op (opstr.op)) /* rabbittus, change 3 */
      return_trace (true);

    if (opstr.op == OpCode_Subrs)")
    rbttext_harfbuzz_change(_cff1 3d
            "  protected:
  const bool desubroutinize;
  const bool drop_hints;
};"
            "  /* rabbittus, change 3: the operators TN 5176 defines for a Private
   * DICT (table 23). */
  static bool is_private_dict_op (op_code_t op)
  {
    switch (op)
    {
      case OpCode_BlueValues: case OpCode_OtherBlues: case OpCode_FamilyBlues: case OpCode_FamilyOtherBlues:
      case OpCode_BlueScale: case OpCode_BlueShift: case OpCode_BlueFuzz: case OpCode_StdHW: case OpCode_StdVW:
      case OpCode_StemSnapH: case OpCode_StemSnapV: case OpCode_ForceBold: case OpCode_LanguageGroup:
      case OpCode_ExpansionFactor: case OpCode_initialRandomSeed: case OpCode_Subrs:
      case OpCode_defaultWidthX: case OpCode_nominalWidthX:
\treturn true;
      default:
\treturn false;
    }
  }

  protected:
  const bool desubroutinize;
  const bool drop_hints;
};")
    # Change 4: a moveto held until a segment follows it.
    rbttext_harfbuzz_change(_cff1 4a
            "\tHB_FALLTHROUGH;

      default:
\tSUPER::flush_args_and_op (op, env, param);
\tbreak;
    }
  }
  static void flush_args (cff1_cs_interp_env_t &env, flatten_param_t& param)"
            "\tHB_FALLTHROUGH;

      default:
\t/* rabbittus, change 4: a moveto is held until a segment follows it. */
\tif ((op == OpCode_rmoveto || op == OpCode_hmoveto || op == OpCode_vmoveto) && hold_move (op, env, param))
\t  return;
\tif (op == OpCode_endchar)
\t  param.held_moves = 0;
\telse
\t  flush_held_move (param);
\tSUPER::flush_args_and_op (op, env, param);
\tbreak;
    }
  }

  /* rabbittus, change 4: the move's delta, as HarfBuzz's drawing reads it
   * (the top of the stack), added to what is held. False, nothing held, for
   * a move without its operands, which is written as it is. */
  static bool hold_move (op_code_t op, cff1_cs_interp_env_t &env, flatten_param_t& param)
  {
    unsigned int count = env.argStack.get_count ();
    unsigned int needed = op == OpCode_rmoveto ? 2 : 1;
    if (count < env.arg_start + needed)
    {
      flush_held_move (param);
      return false;
    }
    double dx = 0, dy = 0;
    if (op == OpCode_rmoveto)
    {
      dx = env.argStack[count - 2].to_real ();
      dy = env.argStack[count - 1].to_real ();
    }
    else if (op == OpCode_hmoveto)
      dx = env.argStack[count - 1].to_real ();
    else
      dy = env.argStack[count - 1].to_real ();
    env.clear_args ();
    if (param.held_moves == 0)
    {
      param.held_op = op;
      param.held_dx = dx;
      param.held_dy = dy;
    }
    else
    {
      param.held_dx += dx;
      param.held_dy += dy;
    }
    param.held_moves++;
    return true;
  }

  /* rabbittus, change 4: one held move written as it came, merged ones as an
   * rmoveto. */
  static void flush_held_move (flatten_param_t& param)
  {
    if (!param.held_moves) return;
    str_encoder_t  encoder (param.flatStr);
    number_t n;
    op_code_t op = param.held_moves == 1 ? param.held_op : (op_code_t) OpCode_rmoveto;
    if (op != OpCode_vmoveto)
    {
      n.set_real (param.held_dx);
      encoder.encode_num_cs (n);
    }
    if (op != OpCode_hmoveto)
    {
      n.set_real (param.held_dy);
      encoder.encode_num_cs (n);
    }
    encoder.encode_op (op);
    param.held_moves = 0;
  }

  static void flush_args (cff1_cs_interp_env_t &env, flatten_param_t& param)")
    # Change 8's second place: the flattened subset has no local subroutines.
    rbttext_harfbuzz_change(_cff1 8b
            "      if (plan.subset_localsubrs[i].length > 0)"
            "      if ((unsigned) i < plan.subset_localsubrs.length && /* rabbittus, change 8 */
\t  plan.subset_localsubrs[i].length > 0)")
    file(READ "${_source}/src/hb-subset-cff-common.hh" _common)
    rbttext_harfbuzz_change(_common 4b
            "  const cff2_instancing_plan_t *instancer = nullptr;
  bool emitted_blend = false;
};"
            "  const cff2_instancing_plan_t *instancer = nullptr;
  bool emitted_blend = false;

  /* rabbittus, change 4: the moves the CFF1 flattener holds back. */
  unsigned int held_moves = 0;
  op_code_t held_op = OpCode_Invalid;
  double held_dx = 0;
  double held_dy = 0;
};")

    file(READ "${_source}/src/hb-subset.cc" _subset)
    # Change 5: a list only read.
    rbttext_harfbuzz_change(_subset 5
            "static hb_tag_t known_tables[] {"
            "static const hb_tag_t known_tables[] { /* rabbittus, change 5 */")
    # Change 6: a key used only for its address.
    rbttext_harfbuzz_change(_subset 6a
            "hb_user_data_key_t _hb_subset_accelerator_user_data_key = {};"
            "const hb_user_data_key_t _hb_subset_accelerator_user_data_key = {}; /* rabbittus, change 6 */")
    file(READ "${_source}/src/hb-subset-accelerator.hh" _accelerator)
    rbttext_harfbuzz_change(_accelerator 6b
            "extern HB_INTERNAL hb_user_data_key_t _hb_subset_accelerator_user_data_key;"
            "extern HB_INTERNAL const hb_user_data_key_t _hb_subset_accelerator_user_data_key; /* rabbittus, change 6 */")
    rbttext_harfbuzz_change(_accelerator 6c
            "    return &_hb_subset_accelerator_user_data_key;"
            "    return const_cast<hb_user_data_key_t *> (&_hb_subset_accelerator_user_data_key); /* rabbittus, change 6 */")

    file(READ "${_source}/src/hb-ot-cff1-table.cc" _table)
    # Change 7: the test by the last byte, and its one use.
    rbttext_harfbuzz_change(_table 7a
            "static bool
_cff1_charstring_may_end_in_seac (const hb_ubytes_t &str)
{
  if (unlikely (!str.length || str[str.length - 1] != OpCode_endchar))
    return false;

  unsigned int end = str.length - 1;
  if (!end) return false;

  unsigned int last = str[end - 1];

  /* Type 2 numbers are not self-synchronizing when read backwards.
   * Keep interpreting if any number encoding could end at endchar. */
  if (OpCode_OneByteIntFirst <= last && last <= OpCode_OneByteIntLast)
    return true;
  if (end >= 2 &&
      OpCode_TwoBytePosInt0 <= str[end - 2] &&
      str[end - 2] <= OpCode_TwoByteNegInt3)
    return true;
  if (end >= 3 && str[end - 3] == OpCode_shortint)
    return true;
  if (end >= 5 && str[end - 5] == OpCode_fixedcs)
    return true;

  /* A subroutine can leave the seac operands on the shared stack. */
  return last == OpCode_callsubr || last == OpCode_callgsubr;
}"
            "/* rabbittus, change 7: _cff1_charstring_may_end_in_seac() removed. */")
    rbttext_harfbuzz_change(_table 7b
            "  if (unlikely (!_cff1_charstring_may_end_in_seac (str))) return false;
"
            "")

    file(READ "${_source}/src/hb-ot-cff2-table.hh" _cff2)
    # Change 8's first place: the push's failure by the list's own flag.
    rbttext_harfbuzz_change(_cff2 8a
            "\tif (unlikely (font == &Crap (cff2_font_dict_values_t))) goto fail;"
            "\tif (unlikely (fontDicts.in_error ())) goto fail; /* rabbittus, change 8 */")

    file(READ "${_source}/src/OT/glyf/SimpleGlyph.hh" _simple)
    # Change 9: the repeat cut to the points left, as read_flags() cuts it.
    rbttext_harfbuzz_change(_simple 9
            "\trepeat = *glyph + 1;
\tglyph++;
"
            "\trepeat = *glyph + 1;
\tglyph++;
\trepeat = hb_min (repeat, num_coordinates - coords_with_flags); /* rabbittus, change 9 */
")

    rbttext_harfbuzz_write("${_dest}/OT/glyf/CompositeGlyph.hh" "${_glyph}")
    rbttext_harfbuzz_write("${_dest}/hb-subset-cff1.cc" "${_cff1}")
    rbttext_harfbuzz_write("${_dest}/hb-subset-cff-common.hh" "${_common}")
    rbttext_harfbuzz_write("${_dest}/hb-subset.cc" "${_subset}")
    rbttext_harfbuzz_write("${_dest}/hb-subset-accelerator.hh" "${_accelerator}")
    rbttext_harfbuzz_write("${_dest}/hb-ot-cff1-table.cc" "${_table}")
    rbttext_harfbuzz_write("${_dest}/hb-ot-cff2-table.hh" "${_cff2}")
    rbttext_harfbuzz_write("${_dest}/OT/glyf/SimpleGlyph.hh" "${_simple}")
endfunction()
