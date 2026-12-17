/*
 * rbtrend_pass_viewport_scissor_draft.h - Rend: a draw refused in a pass
 * that hasn't set its viewport or its scissor rectangle since
 * BEGIN_RENDERING (card S110, Rend's half, decided 2026-12-16 with the
 * user: a).
 *
 * DRAFT, not approved. Not built, not in any target.
 *   Version 1: the first. Version 2, lens 1 (every draw and pass command);
 *   3, lens 2 (the result and the message); 4, lens 3 (the tests); 5,
 *   lens 4 (cost, ABI, the whole against the card).
 *   Findings: the workspace's prompts/owed_drafts_04_s110r_record.md.
 * Text and behaviour only: no declaration, type, value or result code
 * changes (rabbittus 0.3.0, untagged).
 *
 * Written against include/render/rbtrendcommands.h, include/render/rbtrendcontext.h
 * (RBTREND_ERROR) and src/render/rbtrendcommands.cpp, rbtrendpass.cpp as
 * read on 2026-12-16 (rabbittus 0.3.0, untagged, commit 88f958a), abi.txt,
 * and Carrottus GPU's half: ../carrottus/crgpu_pass_viewport_scissor_draft.h,
 * version 5 (card S114 in the workspace's DECISIONS.md), the rule this one
 * holds callers to.
 *
 * Every item below is marked [ADDED], [CHANGED] or [REMOVED]; nothing
 * unmarked changes. Every item is [CHANGED] text on a declaration
 * rbtrendcommands.h already makes, so each is a comment here (the form of
 * drafts/built/rbtrend_readback_draft.h; a [CHANGED] declaration the header
 * already makes isn't repeated). The file compiles after rbtrend.h, with
 *   clang/gcc -fsyntax-only -std=c11 -Wall -Wextra -Werror -pedantic -I include -I ../carrottus/include -x c
 *   clang/g++ -fsyntax-only -std=c++17 -Wall -Wextra -Werror -pedantic -I include -I ../carrottus/include -x c++
 * with -DCRGPU_COMPILE_VULKAN_API=1 -DCARROTTUS_PLATFORM_LINUX=1 (the build
 * machine's set).
 *
 * ---------------------------------------------------------------------------
 * Why
 * ---------------------------------------------------------------------------
 *
 * Carrottus GPU's rule (its half of S110): a rendering pass starts with no
 * viewport and no scissor rectangle, a draw reads the pair set at index 0
 * since its pass began, and a draw with either not set since then is
 * undefined: a crash on one Vulkan driver, nothing drawn on D3D12, the
 * whole target on Metal. Carrottus refuses nothing (a draw is `void`), so
 * a caller of Rend that forgets the pair in one pass sees it only where its
 * backend happens to break: on Metal, where its tests pass, never. Rend
 * already walks every command it sends and keeps a refusal for the
 * compile; one flag per list, reset by each pass, lets it refuse the omission on every backend
 * alike, on the build machine, before anything reaches Carrottus GPU. No
 * default viewport is set at BEGIN_RENDERING (the card's b): which part of
 * the target a pass draws to is the caller's choice, and a default would
 * hide it.
 *
 * What a caller of Rend sends today that the rule touches:
 * BEGIN_RENDER_PASS already sends both (rbtrendpass.cpp, 121 to 136: a
 * viewport and a scissor rectangle over the whole of the first target, at
 * index 0), so its passes are unchanged. Only a pass begun with
 * BEGIN_RENDERING has to send them itself. Rend records no bundle
 * (crgpu_command_list_execute_bundle() is called nowhere in src/), so
 * Carrottus' "again after each execute_bundle" has no counterpart here.
 *
 * ---------------------------------------------------------------------------
 * The refusal
 * ---------------------------------------------------------------------------
 *
 * Where: at the send, as the card decides, through the path every send
 * refusal already takes. rbtrend_command_list_send() returns nothing and
 * keeps the first refusal of a recording; the next
 * rbtrend_command_list_compile() fails with it, its RBTREND_ERROR's message
 * starting with the send's index ("command 7: ..."), and records nothing
 * into Carrottus GPU (the compile stops before its walk), so nothing is
 * submitted. The refused draw isn't recorded; the list stays refused until
 * rbtrend_command_list_reset(); later sends are still checked and
 * recorded, the first refusal the one reported, ahead of any failure only
 * the compile's walk finds, even at an earlier command.
 *
 * Where in the send: after each command's own checks, each keeping its
 * own message; three sites. (1) The eight recorded draws: at the end of
 * the send's chain of tests, after the indirect (`rbtrendcommands.cpp`
 * 1418), DISPATCH_MESH (1474) and DRAW_PARTICLES (2212) checks, before
 * the command is kept (about 2271). (2) DRAW_LIST: in
 * rbtrend_draw_list_expand(), after "not built" and the material checks,
 * before the empty return (`rbtrenddrawlist.cpp` 97 to 111). (3)
 * DRAW_BATCH: in rbtrend_batch_expand(), after "not begun", before the
 * empty return (`rbtrendbatch.cpp` 310 to 314). So the shared test (the
 * bits and the name) sits in rbtrend_internal.hpp. The bits change in
 * each command's branch, after its checks, on every send, an expansion's
 * included (BEGIN_RENDER_PASS's own sends set them); the draws an
 * expansion sends pass the test again, harmlessly.
 *
 * The result: RBT_RESULT_INVALID_ARGUMENT, the code of every other rule a
 * command breaks (a draw outside a pass, a draw before a pipeline). No new
 * code: the omission is a bug in the caller's recording, fixed in its code,
 * not a failure a caller would branch on at run time (CONVENTIONS.md,
 * "Error handling", "Codes").
 *
 * The flag: a `uint8_t` on the list beside `recording_error` (in its
 * padding: the list grows by nothing), three bits (a pass is open; its
 * viewport is missing; its scissor rectangle is missing), cleared by
 * rbtrend_command_list_reset(). The missing bits are set only while a
 * pass is open.
 *   - BEGIN_RENDERING: open, both missing (BEGIN_RENDER_PASS expands into a
 *     BEGIN_RENDERING, so the same). One sent while a pass is open leaves
 *     the bits as they are, so the compile's walk reports the nesting.
 *   - SET_VIEWPORTS with `_first_viewport` 0 and `_viewport_count` at least
 *     1, while open: the viewport's bit cleared. SET_SCISSOR_RECTS likewise,
 *     with `_first_scissor_rect` 0. Outside a pass, or not setting index 0,
 *     they clear nothing (Carrottus' rule reads index 0 only).
 *   - END_RENDERING: all cleared.
 *   - A draw with either missing bit set: refused. A draw while closed
 *     is left to the compile's pass scope ("draw command recorded outside a
 *     rendering pass"), as today (an empty DRAW_LIST or DRAW_BATCH sends
 *     nothing, so there it is accepted).
 * The draws: DRAW, DRAW_INDEXED, DRAW_INSTANCED, DRAW_INSTANCED_INDEXED,
 * DRAW_INDIRECT, DRAW_INDEXED_INDIRECT, DISPATCH_MESH, DRAW_LIST,
 * DRAW_BATCH and DRAW_PARTICLES: every command allowed inside a pass that
 * draws: "every draw command", the ten being today's; one a later version
 * adds is under the rule from its first (the build's table of draws is a
 * switch with no default, so -Wswitch names a new type). Each is checked
 * as sent, before an expansion sends: a DRAW_LIST or
 * DRAW_BATCH is refused whatever it holds, an empty one included, so the
 * refusal doesn't depend on what a frame happens to draw. Every other
 * command is refused inside a pass already, or draws nothing.
 *
 * The messages, one per bit, the viewport's checked first (CONVENTIONS.md,
 * "Error handling": one condition, one message), each naming the state
 * missing, after the compile's "command N: ":
 *   "<COMMAND> in a pass that hasn't set viewport 0 since its BEGIN_RENDERING"
 *   "<COMMAND> in a pass that hasn't set scissor rectangle 0 since its BEGIN_RENDERING"
 * <COMMAND> is the type's name as the send's other messages spell it
 * ("DRAW_INDEXED_INDIRECT"). Rend has no function naming a command type
 * (rbtrend_rt_command_name(), in rbtrendraytracing_internal.hpp, covers
 * ray tracing's five), so the build adds a static inline one for the ten
 * draws in rbtrend_internal.hpp.
 *
 * Cost: the state is tested first, the type second
 * (`(bits & MISSING) && is_draw(type)`), so a send in the steady state pays
 * one byte test, predicted not taken. BEGIN_RENDERING (1280), SET_VIEWPORTS
 * (1390) and SET_SCISSOR_RECTS (1404) update the bits in the branches they
 * already have; END_RENDERING, which has none, adds one comparison per
 * send. No allocation, no new pass over the commands, nothing at the
 * compile; reset gains one store.
 *
 * ---------------------------------------------------------------------------
 * The header's text (rbtrendcommands.h)
 * ---------------------------------------------------------------------------
 *
 * [CHANGED] RBTREND_COMMAND_SET_VIEWPORTS (316 to 320). Was: "Sets
 * `_viewport_count` viewports, the first of them viewport
 * `_first_viewport`." Now:
 *
 *   Sets `_viewport_count` viewports, the first of them viewport
 *   `_first_viewport`, for the following draws of the same pass. Draws read
 *   viewport 0. A pass starts with none (BEGIN_RENDERING): one set outside a
 *   pass, or in an earlier pass, counts for no draw.
 *
 * [CHANGED] RBTREND_COMMAND_SET_SCISSOR_RECTS (321 to 325). Was: "Sets
 * `_scissor_rect_count` scissor rectangles, the first of them rectangle
 * `_first_scissor_rect`." Now:
 *
 *   Sets `_scissor_rect_count` scissor rectangles, the first of them
 *   rectangle `_first_scissor_rect`, for the following draws of the same
 *   pass. Draws read rectangle 0. A pass starts with none
 *   (BEGIN_RENDERING): one set outside a pass, or in an earlier pass,
 *   counts for no draw.
 *
 * [CHANGED] RBTREND_COMMAND_BEGIN_RENDERING (326 to 338): a paragraph
 * added after the first:
 *
 *   A pass starts with no viewport and no scissor rectangle, whatever was
 *   set before it. Send SET_VIEWPORTS and SET_SCISSOR_RECTS, each setting
 *   index 0, before the pass's first draw. A draw sent in a pass with
 *   either not set since its BEGIN_RENDERING is refused at the send
 *   (rbtrend_command_list_send()), whatever it would draw.
 *
 * [CHANGED] RBTREND_COMMAND_BEGIN_RENDER_PASS (494 to 502): a sentence
 * added at the end:
 *
 *   So its draws meet BEGIN_RENDERING's rule for the viewport and scissor
 *   rectangle; a SET_VIEWPORTS or SET_SCISSOR_RECTS sent after it replaces
 *   its own.
 *
 * [CHANGED] RBTREND_COMMAND_DRAW_BATCH (883 to 895): the second paragraph
 * ends with a sentence added:
 *
 *   It sets neither the viewport nor the scissor rectangle: it draws with
 *   the pass's, and is refused at the send, as every draw is, in a pass
 *   that hasn't set them (BEGIN_RENDERING), even with no shapes.
 *
 * [CHANGED] rbtrend_command_list_send() (2040 to 2183): a paragraph added
 * after the list of malformed commands, before "BEGIN_RENDER_PASS,
 * SET_COMPUTE_PASS and DRAW_LIST are expanded here", and that sentence
 * made "BEGIN_RENDER_PASS, SET_COMPUTE_PASS, DRAW_LIST and DRAW_BATCH are
 * expanded here" (DRAW_BATCH is, rbtrendcommands.cpp 1223 to 1238, and
 * its own comment says so):
 *
 *   A draw is refused the same way in a pass that hasn't set viewport 0
 *   and scissor rectangle 0 since its
 *   BEGIN_RENDERING (that command's rule): DRAW, DRAW_INDEXED,
 *   DRAW_INSTANCED, DRAW_INSTANCED_INDEXED, DRAW_INDIRECT,
 *   DRAW_INDEXED_INDIRECT, DISPATCH_MESH, DRAW_LIST, DRAW_BATCH and
 *   DRAW_PARTICLES, as sent, whatever a list or batch holds. A draw sent
 *   outside any pass is the compile's to refuse
 *   (rbtrend_command_list_compile()); an empty DRAW_LIST or DRAW_BATCH
 *   there sends nothing and is accepted.
 *
 * [CHANGED] rbtrend_command_list_compile() (2185 to 2319): "the commands a
 * BEGIN_RENDER_PASS, SET_COMPUTE_PASS or DRAW_LIST stands for counting as
 * that one send" made "... SET_COMPUTE_PASS, DRAW_LIST or DRAW_BATCH ...",
 * and after "reported here" a sentence added: "Such a refusal is reported
 * before any failure the rest of this list finds, even at an earlier
 * command." And under "Also fails on", after "a draw in a pass that hasn't
 * set a pipeline": "a draw in a pass that hasn't set viewport 0 and
 * scissor rectangle 0 since its BEGIN_RENDERING (refused at the send,
 * rbtrend_command_list_send());".
 *
 * The build also corrects two internal comments that count three expanding
 * commands (`rbtrendcommands.cpp` 1191; `command_sends` in
 * rbtrend_internal.hpp). Not changed: the draws' own comments (each is "inside a pass", and the send's list names
 * them); DRAW_LIST and DRAW_PARTICLES ("as the draws are"); RBTREND_COMMAND
 * and RBTREND_ERROR.
 *
 * ---------------------------------------------------------------------------
 * ABI and version
 * ---------------------------------------------------------------------------
 *
 * Read against abi.txt: no declaration, type, enumerator or layout changes,
 * so `./check.sh abi` is unchanged and no `--update-abi` is owed. A
 * behaviour break all the same: a recording that compiled before (a draw in
 * a BEGIN_RENDERING pass with no SET_VIEWPORTS or SET_SCISSOR_RECTS of its
 * own) now fails its compile. Before 1.0 a minor may break callers; this
 * one is named in the build's commit and in RBTREND_TODO.md. The version
 * macros aren't raised by the draft (rabbittus is untagged at 0.3.0). It
 * has to land before 1.0: after it, a new refusal of a recording that
 * compiled fits neither a patch nor a minor (rbtcore.h 46 to 50).
 *
 * Every caller in the workspace that sends BEGIN_RENDERING was read (the
 * record lists them): each sets both after it, through a path one of them
 * takes only when a pipeline is pending (to be confirmed by a run), or
 * draws nothing. The build runs those callers' suites on it before
 * `./check.sh --update-locks`.
 *
 * ---------------------------------------------------------------------------
 * Tests (rabbittustests' rbtrend_gpu_tests.c; none runs now)
 * ---------------------------------------------------------------------------
 *
 * In test_pass_viewport_scissor and test_pass_viewport_scissor_draws
 * (named in the file's opening list and README's table), beside
 * test_render_pass, test_draw_list, test_batch, test_particles_refusals,
 * the indirect tests and test_mesh_shading, with a helper that sends
 * BEGIN_RENDERING alone (begin_pass sends both) and set_view_rect for both.
 * Each refusal sequence is otherwise valid (pipeline, vertex buffer, push
 * constants as test_draw's), so today's compile returns RBT_RESULT_OK, and
 * each message is compared whole (strcmp). The refusal tests only compile:
 * a compile that returns OK fails the CHECK, is reset and never submitted,
 * so no undefined draw reaches a driver before the build.
 *
 * Seen failing first, by CHECK, on Vulkan on the build machine (RADV,
 * `--device` 0; llvmpipe if it runs; both recorded in README's table).
 * The validation layer fails nothing yet: no messenger until card S37's,
 * and its VUIDs (07831, 07832; 01224 for T6) print only in a run by hand
 * with the SDK's layer. At the Mac's port pass the new tests run first
 * against rabbittus before the build (88f958a), to see them fail on Metal,
 * then on it; Windows the same, only at the user's call (X65). After the
 * build, the whole of rbtrend_gpu_tests passes on both devices: the guard
 * against over-refusal for every draw kind (each has a test through
 * begin_pass) and for passes with no draw or no sets.
 *
 *   T1 nothing set: BEGIN_RENDERING, pipeline, vertex buffer, push
 *      constants, DRAW (command 4), END_RENDERING. The compile returns
 *      RBT_RESULT_INVALID_ARGUMENT, "command 4: DRAW in a pass that hasn't
 *      set viewport 0 since its BEGIN_RENDERING"; the submit then returns
 *      RBT_RESULT_INVALID_ARGUMENT (not compiled), the instance's last
 *      submission (rbtrend_instance_get_last_submission()) unchanged.
 *   T2 viewport only: names scissor rectangle 0. T3 scissor only: viewport 0.
 *   T4 both set before BEGIN_RENDERING, none in the pass: refused.
 *   T5 two passes, both set in the first only: the second's draw refused,
 *      at its own index.
 *   T6 not from index 0: SET_VIEWPORTS from index 1; SET_VIEWPORTS of
 *      count 0 from 0; SET_SCISSOR_RECTS from index 1: each refused, naming
 *      viewport 0, viewport 0, scissor rectangle 0.
 *   T7 each of the ten refused in a pass with neither set: the six draws,
 *      DISPATCH_MESH (with mesh shading), DRAW_LIST (with a draw; empty),
 *      DRAW_BATCH (with shapes; begun empty), DRAW_PARTICLES; each message
 *      names its own command.
 *   T7b each command's own check first, in a pass with neither set: a
 *      DRAW_LIST with a NULL list, one not built, a DRAW_BATCH not begun, an
 *      indirect draw with a NULL `_buffer`, DRAW_PARTICLES with NULL
 *      `_particles`: each gets its own message, not the viewport's.
 *   T8 accepted, pixels read back (regression guards, passing before the
 *      build): BEGIN_RENDER_PASS and a draw with no sets of its own;
 *      BEGIN_RENDERING, both from 0, a second pipeline, a draw; a DRAW_BATCH.
 *   T9 the index: BEGIN_RENDER_PASS, DRAW_LIST, END_RENDERING,
 *      BEGIN_RENDERING, pipeline, vertex buffer, DRAW: the DRAW's own send
 *      (6), an expansion counting as one send.
 *   T9b nesting (a guard): BEGIN_RENDERING, both, BEGIN_RENDERING, DRAW:
 *      the compile's "BEGIN_RENDERING while another rendering pass is open".
 *   T10 order: a draw outside any pass at command 0, then a pass whose draw
 *      is refused: the later index is named; two refused draws: the first.
 *      And a draw outside any pass alone: still "draw command recorded
 *      outside a rendering pass" (a guard).
 *   T11 reset: a refusal inside an open pass left unclosed, reset, then a
 *      draw with no pass: the compile's "outside a rendering pass", not the
 *      viewport's (a stale open bit would give that).
 *
 * test_frame_allocations (the no-allocation test) runs unchanged: the bits
 * are not allocated. make_destroyed_tests.py: no new call.
 *
 * ---------------------------------------------------------------------------
 * What was compared
 * ---------------------------------------------------------------------------
 *
 *   - Carrottus GPU's half (../carrottus/crgpu_pass_viewport_scissor_draft.h,
 *     version 5): this draft refuses exactly what that rule leaves
 *     undefined, for the calls Rend records (no bundles), from index 0.
 *   - Vulkan: VUID-vkCmdDraw-None-07831 and -07832 (viewport and scissor
 *     dynamic and never set), on every draw command; the validation layer
 *     reports them only on Vulkan, and only for the command buffer, not the
 *     pass: a pair set in an earlier pass passes the layer and breaks on
 *     Metal. Rend's flag is per pass, so it catches what the layer can't.
 *   - D3D12: a command list starts with no viewport and no scissor
 *     rectangle, scissor testing always on: nothing drawn, no debug layer
 *     message.
 *   - Metal: each pass is a new MTLRenderCommandEncoder whose viewport and
 *     scissor cover the attachment: the omission draws, which is where
 *     the card's run found its callers' tests passing.
 *   - Hazel: `.refs/` is missing on this machine; not compared.
 */

#include <rbtrend.h>
