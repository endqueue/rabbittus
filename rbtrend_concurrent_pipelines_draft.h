/*
 * rbtrend_concurrent_pipelines_draft.h - Rend: shaders, binding layouts,
 * samplers and pipelines made on other threads than the one using the
 * instance (card A88).
 *
 * DRAFT, not approved. Version 5, 2026-12-22 (1, then lenses 1 to 4).
 * Not built, not in any target.
 * Card A88, decided 2026-12-01 with the user (as recommended: "yes, after
 * S88" (S100 since 2026-12-04); "tested under TSan"), widened 2026-12-22
 * with the user: binding layouts and samplers made the same way, as card
 * S100's draft takes descriptor set layouts and samplers. No version raise
 * while Rabbittus' 0.3.0 is untagged.
 *
 * Rests on card S100's draft, ../carrottus/crgpu_concurrent_pipelines_draft.h,
 * version 5 (SHA-256 with carriage returns removed
 * 064066b93593f2abd24cc7ee526efcfb75e3b51f1158ab16eed10109bbaa9c3e),
 * approved as written 2026-12-22 (card S134, its Q1 to Q6 as recommended):
 * this draft promises nothing it doesn't, and is built after it.
 *
 * Written unattended on the Fedora desktop (X64) against rabbittus df5bd62
 * (0.3.0, untagged), as read on 2026-12-22: include/render/rbtrendcontext.h,
 * "Threads" (13 to 110) and "Destroying" (111 to 143);
 * include/render/rbtrendpipeline.h, @par Threads (16 to 25), the two layout
 * creates (108 to 193), the graphics and compute creates (662 to 729, 825 to
 * 855) and the destroys' Thread: lines (302, 740, 866, 1085);
 * include/render/rbtrendshader.h, rbtrend_shader_create() (114 to 156) and
 * its destroy (158 to 170); include/render/rbtrendimages.h, @par Threads
 * (12 to 22) and rbtrend_sampler_create() (1314 to 1333);
 * src/rbtoverlap.hpp; and the source under the six creates (below, "What
 * they share").
 *
 * Every item below is marked [ADDED], [CHANGED] or [REMOVED]; nothing
 * unmarked changes. Every public change is a comment: the six declarations
 * are repeated unchanged so their comments sit on them, each comment given
 * whole as it would read, and the file compiles after the real headers
 * (rbtrend.h first) with
 *   clang -fsyntax-only -std=c11 -Wall -Wextra -Werror -pedantic -x c
 *   clang -fsyntax-only -std=c++17 -Wall -Wextra -Werror -pedantic -x c++
 * and the same with gcc and g++, -I include -I ../carrottus/include, for
 * each backend's definitions (CRGPU_COMPILE_VULKAN_API, _D3D12_API,
 * _METAL_API). What the build changes behind the header (Rend's source) is
 * listed as such, marked the same way.
 *
 * ---------------------------------------------------------------------------
 * Why
 * ---------------------------------------------------------------------------
 *
 * A driver's compile is milliseconds to seconds, so a pipeline is made when
 * its shaders and states are known, never inside a frame (CONVENTIONS.md,
 * "The GPU's own costs"). A caller that learns what it needs while it draws
 * (a set of materials arriving, a target format first met) makes those
 * pipelines then, and today only between its own frames: every create takes
 * the instance, which one caller at a time uses (rbtrendcontext.h,
 * "Threads"), so a compile on another thread would stop every recording,
 * compile and submission for its length. Card S100 lets Carrottus GPU make
 * shader modules, descriptor set layouts, samplers and pipelines on one
 * device from any thread while it records and submits on another; this
 * draft does the same one layer up, for the creates that reach those calls
 * and nothing else, and says what the instance then guards. No declaration,
 * result code or struct changes.
 *
 * Which calls (the card's three, and the two settled 2026-12-22):
 * rbtrend_shader_create(), rbtrend_binding_layout_create(),
 * rbtrend_binding_layout_create_from_shaders(), rbtrend_sampler_create(),
 * rbtrend_graphics_pipeline_create() and rbtrend_compute_pipeline_create().
 * A pipeline's inputs and the pipeline: a caller making a pipeline off the
 * drawing thread makes its shaders and layouts there too, and a layout and
 * a sampler are what S100 takes beside them. Their destroys already overlap
 * calls on other handles (they only queue: "Destroying") and change only in
 * what they now meet (below). Out, with why:
 * - binding sets (create, update): they take a descriptor set from their
 *   layout's pools, which the instance's caller also gives sets back to, and
 *   Carrottus GPU keeps set creation and update ordered device calls (S100,
 *   "Out"). A card of their own.
 * - materials (rbtrendmaterial.h): a material makes binding sets and takes
 *   ranges of the instance's material arena, as sets, the same.
 * - a batch's pipelines and Rend's own (rbtrendbatch.h, the built-in passes,
 *   rbtrend_instance_get_fullscreen_vertex_shader()): made inside a compile
 *   or on first use into the instance's own tables, under the instance.
 *   Card A95 (Rend's commands' pipelines prepared ahead, from any thread) is
 *   that work, after this one.
 * - rbtrend_shader_create_own() and Rend's own calls of the six creates
 *   (rbtrendbuiltin.cpp, rbtrendbatch.cpp, rbtrendparticles.cpp,
 *   rbtrendatmosphere.cpp, rbtrendlit.cpp, rbtrendraytracing.cpp): they run
 *   inside a call that holds the instance, and stay there; the guards below
 *   make them safe beside a caller's create on another thread.
 *   rbtrend_shader_create_own() opens making SHARE as the public create
 *   does (it shares its code), losing nothing: it is reached only inside
 *   entered calls. [CHANGED] The getters that make Rend's shaders and
 *   layouts on their first call, today checked only through the create
 *   inside them, open the instance's guard themselves (RBTREND_ENTER after
 *   their null and stale checks), so they stay under the instance and stay
 *   checked: rbtrend_instance_get_fullscreen_vertex_shader()
 *   (rbtrendbuiltin.cpp 29 to 45), rbtrend_lit_get_shader() (rbtrendlit.cpp
 *   1418 to 1434) and the lit layout getters (1487 to 1520, 2006). A
 *   handle one returns may be named by a create on another thread once
 *   handed over.
 *
 * ---------------------------------------------------------------------------
 * [CHANGED] rbtrendcontext.h, "Threads": the paragraphs that change, whole
 * ---------------------------------------------------------------------------
 *
 * The opening rule (13 to 23) stays. The paragraph that lists what meets in
 * the instance (25 to 28) reads:
 *
 *   That is every call that takes the instance or a handle created from it,
 *   the create calls included but the six making ones and the destroy
 *   calls mostly excepted (below), because they meet in state the instance
 *   holds: [CHANGED: "but the six making ones"]
 *
 * The list after it (29 to 54) stays. "What may overlap, by exception"
 * gains one item, after the destroys:
 *
 *   [ADDED] - Making shaders and pipelines (card A88; the name covers the
 *     layouts and samplers they need):
 *     rbtrend_shader_create(), rbtrend_binding_layout_create(),
 *     rbtrend_binding_layout_create_from_shaders(), rbtrend_sampler_create(),
 *     rbtrend_graphics_pipeline_create() and
 *     rbtrend_compute_pipeline_create(). Each may overlap any call on the
 *     same instance but the instance's own destroy: the others of these on
 *     any number of threads, a compile, a submission,
 *     rbtrend_instance_next_frame(), rbtrend_instance_wait_idle(), a
 *     readback, a resize, a trim of the render targets, a binding set's
 *     create, update and destroy, every destroy. So a driver's compile may
 *     run on a thread of the caller's while another draws. With it:
 *     - What a create reads is the caller's to keep alive and unchanged
 *       until it returns: its desc or arguments and what they point to, and
 *       the shaders and binding layouts they name. Any number of creates may
 *       read one shader or layout at once, and a set of a layout may be
 *       created, updated and bound while a pipeline naming the layout is
 *       made. A destroy of a handle a running create reads is a use of it
 *       meanwhile, outside the rule above and not checked: a destroyed
 *       handle is refused only when the destroy came before the call.
 *     - The handle a create returns is used by one caller at a time, as
 *       every handle is. Handing a handle across threads is the caller's to
 *       order, both ways: whatever passes it (a lock, a queue, an atomic
 *       store with release and a load with acquire, a join) orders a
 *       create's writes before the other thread's first use of what it
 *       returns, and a shader's or layout's create (and any destroy of it)
 *       before a create on another thread that names it. A handle read
 *       across threads with nothing between is a data race.
 *     - What the creates share behind the handles (the binding layouts of
 *       the same bindings, the queue of what was destroyed, the serials
 *       telling handles apart) the instance guards itself, with locks never
 *       held across a call into Carrottus GPU, where the driver compiles,
 *       nor across an allocation: a create holds one for a search, a count
 *       or a copy of a list's live entries. The call drawing may wait, at
 *       each place it takes one, for the holds of the creates queued there,
 *       never for a compile in Rend or Carrottus GPU. Whether the driver's
 *       compile delays a submission is the driver's (measured: T6).
 *     - The device's CR_ALLOCATOR is then called from several threads at
 *       once (crcore.h, the allocator's rules): one that locks makes its
 *       lock a wait the drawing thread may meet.
 *     - Each still returns what it returns today, and a failed one changes
 *       nothing another thread sees: no handle, nothing held (a serial a
 *       failed sampler took is a gap no call shows).
 *     Two instances on one device: a create on either may overlap any call
 *     on both, the other's destroy included (the creates call only what
 *     Carrottus GPU lets overlap anything on the device); everything else
 *     still treats them as one
 *     instance (below).
 *
 * The paragraph on two instances (86 to 90) reads:
 *
 *   Two instances share nothing of Rend's, which keeps no state outside an
 *   instance. Whether two callers may then use them at once is Carrottus
 *   GPU's to say, since two instances created on one device call into the
 *   same device. [CHANGED] It lets the calls that make shader modules,
 *   descriptor set layouts, samplers and pipelines overlap any other call on
 *   the device, and nothing else, so the creates above may overlap anything
 *   on any instance of the device; for every other call, treat every
 *   instance on one device as one instance for this rule.
 *
 * The paragraph on calls that block (92 to 95) gains a sentence:
 *
 *   [ADDED] None of them blocks a create on another thread, and no create
 *   blocks one of them but for the holds of the instance's locks ("Making
 *   shaders and pipelines", below).
 *
 * The Debug check's paragraph (101 to 110) reads:
 *
 *   Two overlapping calls are a data race, not a failure the call reports. A
 *   Debug build of Rend checks the rule (rbtcore.h, "Threads") on every
 *   call that takes the instance or a handle of it but the exceptions above:
 *   one that finds a call from another thread still inside the instance
 *   prints both calls' names on stderr, and goes on. The recordings, which
 *   are one caller to a list, are checked on their list, and so are a list's
 *   compile and submit, which check the instance as well. The get_ and find
 *   calls and the destroys are not checked, being the exceptions. [CHANGED]
 *   Nor are the creates of shaders and pipelines against the rest, being
 *   exceptions too; but a create inside the instance while
 *   rbtrend_instance_destroy() waits for the GPU is reported, both names
 *   printed, either way round. It checks overlap, not which thread calls. A
 *   Release build checks nothing.
 *
 * ---------------------------------------------------------------------------
 * [CHANGED] rbtrendpipeline.h, the file comment's @par Threads, whole
 * ---------------------------------------------------------------------------
 *
 * @par Threads
 * The rule is in rbtrendcontext.h ("Threads"). Shaders, pipelines, binding
 * layouts and binding sets are each used by one caller at a time with
 * everything else of their instance, [ADDED] but their creates, which may
 * overlap any call on the instance but its destroy ("Making shaders and
 * pipelines" there). A binding layout's sets share the layout's descriptor
 * pools, and a destroyed set is given back to them inside a later call on
 * the instance, so sets of different layouts are not independent of each
 * other either. The blend presets, rbtrend_vertex_element_type_get_size()
 * and rbtrend_vertex_layout_get_element_index() take no handle, so they may
 * run at once with anything.
 *
 * ---------------------------------------------------------------------------
 * [CHANGED] rbtrendimages.h, the file comment's @par Threads, whole
 * ---------------------------------------------------------------------------
 *
 * @par Threads
 * The rule is in rbtrendcontext.h ("Threads"). A texture, a view and a
 * sampler are each used by one caller at a time with everything else of
 * their instance, [ADDED] but rbtrend_sampler_create(), which may overlap
 * any call on the instance but its destroy ("Making shaders and pipelines"
 * there). A texture's update, readback and resize calls record work and
 * write the image layout Rend tracks for it, which
 * rbtrend_command_list_compile() reads and rbtrend_command_list_submit()
 * writes, so none of them overlaps a compile or submission of a list that
 * uses the texture. A texture's readback (rbtrend_texture2d_get_data())
 * blocks its caller; a readback by request (rbtrend_readback_read()) never
 * does.
 *
 * ---------------------------------------------------------------------------
 * The destroys, unchanged
 * ---------------------------------------------------------------------------
 *
 * rbtrend_shader_destroy(), rbtrend_binding_layout_destroy(),
 * rbtrend_sampler_destroy() and the two pipeline destroys already "may
 * overlap calls on other handles of its instance ... no call may be using
 * [the handle] itself meanwhile", which now includes a create reading it:
 * their words stand. A destroy still only queues; what it queued is
 * released inside a later call of the instance's caller ("Destroying"),
 * never on a create's thread.
 *
 * ---------------------------------------------------------------------------
 * [CHANGED] The six creates, each comment whole
 * ---------------------------------------------------------------------------
 *
 * Each comment as its header has it today, with its Thread: line [ADDED]
 * before its first @param. The declarations are unchanged, repeated so the
 * comments sit on them.
 */

#if __cplusplus
extern "C" {
#endif // __cplusplus

/** [CHANGED] (card A88: Thread: line; read at rbtrendshader.h 114)
 * @brief Creates a shader from a package.
 *
 * Nothing is compiled or reflected: the shader's module is the package's
 * code in the device's own format, and its reflection
 * (rbtrend_shader_get_reflection()) is the package's, the same on every
 * backend.
 *
 * Thread: [ADDED] may overlap any call on the same instance, and on any
 * other instance of its device, but its own instance's destroy (card A88;
 * rbtrendcontext.h, "Threads", "Making shaders and pipelines"). What it
 * reads (@p package and what it points to) is the caller's to keep alive
 * and unchanged until it returns.
 *
 * @param[in]  instance   Instance whose device the shader is created on.
 * @param[in]  package    The shader's code and reflection. Borrowed for the call.
 * @param[out] out_shader Receives the shader; NULL on failure.
 * @param[out] out_error  Why it failed, when it did. May be NULL.
 *
 * @return RBT_RESULT_OK. RBT_RESULT_INVALID_ARGUMENT, checked in this order:
 *         @p instance NULL; @p package NULL (its base wrong: the code
 *         rbt_struct_check() gives); @p out_shader NULL; the stage not one
 *         of the four (then a mesh shader on a device without the feature:
 *         RBT_RESULT_UNSUPPORTED); the entry point NULL or empty; a format's
 *         pointer and size disagreeing (one NULL or 0 and not the other),
 *         or a SPIR-V or DXIL size not a multiple of 4; the reflection
 *         NULL, empty or not a multiple of 4; the entry point using an
 *         acceleration structure (Rend's own traced passes alone bind
 *         one); a compute or mesh shader whose workgroup size is a
 *         specialization constant.
 *         RBT_RESULT_CORRUPT_DATA: the reflection isn't one
 *         tools/rbtrend_reflect wrote (its magic, a count or an offset
 *         reaching past its end, a string not terminated inside it), or it
 *         is for another stage or entry point than the package names.
 *         RBT_RESULT_REND_REFLECTION_MISMATCH: it was written by a tool of
 *         another format version; the message names both. The caller
 *         builds its shaders again with this version's tool.
 *         RBT_RESULT_UNSUPPORTED: a mesh shader on a device without the
 *         feature, or a package without the device's format (the message
 *         names the format). RBT_RESULT_OUT_OF_MEMORY. Or the code for
 *         Carrottus GPU's result if the module can't be made.
 *
 * @see rbtrend_shader_destroy()
 */
RBT_RESULT rbtrend_shader_create(
    rbtrend_instance instance,
    const RBTREND_SHADER_PACKAGE *package,
    rbtrend_shader *out_shader,
    RBTREND_ERROR *out_error);

/** [CHANGED] (card A88: Thread: line; read at rbtrendpipeline.h 108)
 * @brief Creates a binding layout.
 *
 * @p bindings is copied, so it only has to live for this call.
 *
 * Thread: [ADDED] may overlap any call on the same instance, and on any
 * other instance of its device, but its own instance's destroy (card A88;
 * rbtrendcontext.h, "Threads", "Making shaders and pipelines"). What it
 * reads (@p bindings and their names) is the caller's to keep alive and
 * unchanged until it returns.
 *
 * @param[in] instance      Instance whose device the layout is created on.
 * @param[in] bindings      The slots, in any order.
 * @param[in] binding_count Number of elements in @p bindings. From 1 to
 *                          RBTREND_MAX_BINDINGS_PER_LAYOUT.
 * @param[out] out_layout   Receives the layout; NULL on failure.
 * @param[out] out_error    Why it failed, when it did. May be NULL.
 *
 * @return RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT if @p instance,
 *         @p bindings or @p out_layout is NULL, @p binding_count is 0 or
 *         above RBTREND_MAX_BINDINGS_PER_LAYOUT, two entries share a
 *         `_binding`, or an entry has a `_count` of 0, no `_stages`, or a
 *         `_type` that is not a CRGPU_DESCRIPTOR_TYPE;
 *         RBT_RESULT_OUT_OF_MEMORY; or the code for Carrottus GPU's result if the
 *         layout can't be created.
 *
 * @see rbtrend_binding_layout_destroy()
 * @see rbtrend_binding_set_create()
 */
RBT_RESULT rbtrend_binding_layout_create(
    rbtrend_instance instance,
    const RBTREND_BINDING_DESC *bindings,
    uint32_t binding_count,
    rbtrend_binding_layout *out_layout,
    RBTREND_ERROR *out_error);

/** [CHANGED] (card A88: Thread: line; read at rbtrendpipeline.h 138)
 * @brief Creates the binding layout of one set from what shaders declare
 * there.
 *
 * Every binding of set @p set that the entry point of one of @p shaders uses
 * (rbtrendshader.h, "used") is a binding of the layout: its type and count as
 * the shaders declare them (the largest count, where two shaders declare one
 * binding with different counts), and the stages of every shader that uses
 * it. A binding declared and not used is left out, as the pipeline doesn't
 * need it. A module that declares such a binding is then refused on a device
 * that takes a .metallib, where a module declares exactly its sets' layouts
 * (rbtrend_graphics_pipeline_create()): declare in a set only what one of
 * the layout's shaders reads.
 *
 * The layout keeps, for each binding, the shader's name for it (the
 * variable's, or a block's instance name, or its block name if it has none)
 * and, for a uniform or storage buffer, its block's size and members. That
 * is what rbtrend_binding_layout_find(), rbtrend_binding_layout_get_block(),
 * rbtrend_binding_layout_get_uniform_layout() and a material
 * (rbtrendmaterial.h) read. Where two shaders declare one binding the names
 * and members of the first that uses it are kept, and the block of the one
 * that declares it largest. Two declarations of one block may differ in
 * length, each shader declaring the members up to the last it reads, but
 * the shorter's members must be the first of the longer's: the same names,
 * types, offsets, array counts and strides.
 *
 * Thread: [ADDED] may overlap any call on the same instance, and on any
 * other instance of its device, but its own instance's destroy (card A88;
 * rbtrendcontext.h, "Threads", "Making shaders and pipelines"). What it
 * reads (@p shaders and each shader they name) is the caller's to keep
 * alive and unchanged until it returns.
 *
 * @param[in] instance     Instance whose device the layout is created on.
 * @param[in] shaders      The shaders whose declarations make the layout:
 *                         every shader that reads set @p set in any
 *                         pipeline that is to share its sets, so one layout
 *                         serves all of those pipelines (see "Layouts of the
 *                         same bindings" at rbtrend_binding_layout). Not
 *                         NULL, and none of them NULL. The layout doesn't
 *                         keep them.
 * @param[in] shader_count Number of elements in @p shaders. Not 0.
 * @param[in] set          The descriptor set: `set = ...` in GLSL.
 * @param[out] out_layout  Receives the layout; NULL on failure.
 * @param[out] out_error   Why it failed, when it did. May be NULL.
 *
 * @return RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT if an argument is NULL or
 *         0, a shader is of another instance, no shader uses a binding of
 *         @p set, two shaders declare one binding with different types, or
 *         one block with members that differ (not one the start of the
 *         other); RBT_RESULT_LIMIT if the set has more than
 *         RBTREND_MAX_BINDINGS_PER_LAYOUT bindings; RBT_RESULT_OUT_OF_MEMORY;
 *         or the code for Carrottus GPU's result if the layout can't be created.
 *
 * @see rbtrend_binding_layout_destroy()
 */
RBT_RESULT rbtrend_binding_layout_create_from_shaders(
    rbtrend_instance instance,
    const rbtrend_shader *shaders,
    uint32_t shader_count,
    uint32_t set,
    rbtrend_binding_layout *out_layout,
    RBTREND_ERROR *out_error);

/** [CHANGED] (card A88: Thread: line; read at rbtrendimages.h 1314)
 * @brief Creates a sampler.
 *
 * Thread: [ADDED] may overlap any call on the same instance, and on any
 * other instance of its device, but its own instance's destroy (card A88;
 * rbtrendcontext.h, "Threads", "Making shaders and pipelines"). What it
 * reads (@p desc) is the caller's to keep alive and unchanged until it
 * returns.
 *
 * @param[in]  instance    Instance whose device the sampler is created on.
 * @param[in]  desc        Sampler configuration. Only read during the call.
 * @param[out] out_sampler Receives the sampler; NULL on failure.
 * @param[out] out_error   Why it failed, when it did. May be NULL.
 *
 * @return RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT if @p instance, @p desc or
 *         @p out_sampler is NULL; the struct codes for `desc->base`;
 *         RBT_RESULT_OUT_OF_MEMORY; or the code for Carrottus GPU's result if the
 *         sampler can't be created.
 *
 * @see rbtrend_sampler_destroy()
 */
RBT_RESULT rbtrend_sampler_create(
	rbtrend_instance instance,
	const RBTREND_SAMPLER_DESC *desc,
	rbtrend_sampler *out_sampler,
	RBTREND_ERROR *out_error);

/** [CHANGED] (card A88: Thread: line; read at rbtrendpipeline.h 662)
 * @brief Creates a graphics pipeline.
 *
 * Thread: [ADDED] may overlap any call on the same instance, and on any
 * other instance of its device, but its own instance's destroy (card A88;
 * rbtrendcontext.h, "Threads", "Making shaders and pipelines"). What it
 * reads (@p desc, what it points to, and the shaders and binding layouts it
 * names) is the caller's to keep alive and unchanged until it returns.
 *
 * @param[in] instance Instance whose device the pipeline is created on.
 * @param[in]  desc         Pipeline configuration. Only read during the
 *                          call.
 * @param[out] out_pipeline Receives the pipeline; NULL on failure.
 * @param[out] out_error    Why it failed, when it did, naming the field or
 *                          the shader's declaration. May be NULL.
 *
 * @return RBT_RESULT_OK; RBT_RESULT_UNSUPPORTED where a feature the desc needs
 *         is missing (named below); RBT_RESULT_OUT_OF_MEMORY; the struct codes
 *         for `desc->base`; the code for Carrottus GPU's result if the pipeline
 *         can't be created; otherwise RBT_RESULT_INVALID_ARGUMENT, if
 *         @p instance, @p desc or @p out_pipeline is NULL, `fragment_shader` is
 *         NULL, neither or both of `vertex_shader` and `mesh_shader` are
 *         given, a shader was created for another stage than the one it is
 *         given as, a mesh shader comes with vertex bindings or on a device
 *         without CRGPU_FEATURE_MESH_SHADING,
 *         either entry point is NULL or an empty string,
 *         `_vertex_binding_count` is above RBTREND_MAX_VERTEX_BINDINGS, a
 *         counted vertex binding has no elements, a `stride` of 0 or not a
 *         multiple of 4, or an element whose type is not an
 *         RBTREND_VERTEX_ELEMENT_TYPE, whose `offset` is not a multiple of
 *         4, or that ends past the `stride`, the
 *         bindings hold more than CRGPU_MAX_VERTEX_ATTRIBUTES elements in
 *         all, `_push_constant_range_count` is above
 *         RBTREND_MAX_PUSH_CONSTANT_RANGES, a counted push constant range has
 *         no stages, a size of 0, or an offset or size that is not a
 *         multiple of 4, `_cull_mode` is not a CRGPU_CULL_MODE, `_depth_test` is
 *         set with `_depth_compare_op` CRGPU_COMPARE_OP_NEVER,
 *         `color_attachment_count` is above RBTREND_MAX_COLOR_TARGETS or a
 *         counted format is CRGPU_FORMAT_UNKNOWN, `_depth_bias_clamp` is
 *         not 0 on a device without CRGPU_FEATURE_DEPTH_BIAS_CLAMP,
 *         `_blends` differ on one without
 *         CRGPU_FEATURE_INDEPENDENT_BLEND,
 *         `_binding_layout_count` is above RBTREND_MAX_BINDING_LAYOUTS, a
 *         counted entry of `_binding_layouts` is NULL or belongs to another
 *         instance, a shader is of another instance, the shaders don't match
 *         the desc (below).
 *
 * Checked against each shader's reflection (rbtrendshader.h), each failure
 * named in @p out_error:
 *
 * - The entry point named is the SPIR-V's entry point for the stage.
 * - Every binding a shader uses is declared by the binding layout at its
 *   set, with the same type, at least as many descriptors, and the shader's
 *   stage among its `_stages`. A layout may declare more than the shaders
 *   use, as long as each shader's module declares every binding of each set
 *   it reads, with the layout's type and count, and no other: Carrottus GPU's
 *   rule (`crgpu_shader_module_desc`, "Every binding of a set"). A device
 *   that takes a .metallib refuses a module that doesn't, as Carrottus GPU's
 *   result; the others don't check it. Rend's reflection doesn't see the
 *   bindings a compiler left out, so Rend doesn't check it either.
 * - Every byte of a shader's push constant block that a member covers is in
 *   a range whose `stage_flags` include the shader's stage.
 * - Every input the vertex shader uses has a vertex element at each of its
 *   locations, of the same kind of number: a float input from a VEC or
 *   FLOAT element, an int input from an INT element. A `uint` input has no
 *   element type that feeds it and is refused.
 *
 * @see rbtrend_graphics_pipeline_destroy()
 */
RBT_RESULT rbtrend_graphics_pipeline_create(
    rbtrend_instance instance,
    const RBTREND_GRAPHICS_PIPELINE_DESC *desc,
    rbtrend_graphics_pipeline *out_pipeline,
    RBTREND_ERROR *out_error);

/** [CHANGED] (card A88: Thread: line; read at rbtrendpipeline.h 825)
 * @brief Creates a compute pipeline.
 *
 * Thread: [ADDED] may overlap any call on the same instance, and on any
 * other instance of its device, but its own instance's destroy (card A88;
 * rbtrendcontext.h, "Threads", "Making shaders and pipelines"). What it
 * reads (@p desc, what it points to, and the shader and binding layouts it
 * names) is the caller's to keep alive and unchanged until it returns.
 *
 * @param[in] instance Instance whose device the pipeline is created on.
 * @param[in]  desc         Pipeline configuration. Only read during the
 *                          call.
 * @param[out] out_pipeline Receives the pipeline; NULL on failure.
 * @param[out] out_error    Why it failed, when it did. May be NULL.
 *
 * @return RBT_RESULT_OK; RBT_RESULT_OUT_OF_MEMORY; the struct codes for
 *         `desc->base`; the code for Carrottus GPU's result if the pipeline can't
 *         be created; otherwise RBT_RESULT_INVALID_ARGUMENT, if @p instance,
 *         @p desc or @p out_pipeline is NULL, `compute_shader` is
 *         NULL, belongs to another instance or was not created for the
 *         compute stage, `_entry_point` is NULL or an empty string,
 *         `_binding_layout_count` is above RBTREND_MAX_BINDING_LAYOUTS, a
 *         counted entry of `_binding_layouts` is NULL or belongs to another
 *         instance, `_push_constant_range_count` is above
 *         RBTREND_MAX_PUSH_CONSTANT_RANGES, a counted push constant range has
 *         a stage other than compute alone, a size of 0, or an offset or size
 *         that is not a multiple of 4, the shader doesn't match the desc as
 *         rbtrend_graphics_pipeline_create() checks (entry point, bindings,
 *         push constants).
 *
 * @see rbtrend_compute_pipeline_destroy()
 */
RBT_RESULT rbtrend_compute_pipeline_create(
    rbtrend_instance instance,
    const RBTREND_COMPUTE_PIPELINE_DESC *desc,
    rbtrend_compute_pipeline *out_pipeline,
    RBTREND_ERROR *out_error);


#if __cplusplus
}
#endif // __cplusplus

/*
 * ---------------------------------------------------------------------------
 * What they share, and how each is guarded (Rend's source; [CHANGED] where
 * the build changes it)
 * ---------------------------------------------------------------------------
 *
 * Read from rabbittus df5bd62; files under src/render/ unless named. The
 * new object's own fields are not listed: no other thread has it.
 *
 * Read only, written before the instance is handed out or never after:
 * - instance->desc.device, ->features, ->shader_format
 *   (rbtrendpipeline.cpp 316, 328, 989, 1247, 1425, 639; rbtrendimages.cpp
 *   1981): written by rbtrend_instance_create() alone.
 * - The instance's Debug tag, read by RBT_STALE at each create's top:
 *   written dead only by rbtrend_instance_destroy(), which the rule
 *   excludes.
 * - The inputs: a shader's stage, reflection, module and instance
 *   (rbtrendpipeline.cpp 374 to 590, 1180 to 1190, 1407; the reflection
 *   read by rbtrend_binding_layout_create_from_shaders() 1560 to 1645), and
 *   a layout's core->layout and bindings (1239, 1410, 374 to 436): written
 *   at their creates only. Read under the caller's promise that none is
 *   destroyed meanwhile (above).
 * - The reflection reader (rbtrendreflect_table.hpp) and the checks keep no
 *   static state (no `static` object, no thread_local, checked).
 *
 * Shared, and guarded:
 * - The release queue: rbtrend_instance_reserve_release() at each create's
 *   end (rbtrendpipeline.cpp 696, 779, 1253, 1432; rbtrendimages.cpp 1987)
 *   and rbtrend_instance_unreserve_release() on a failure (1648): under
 *   release_mutex already (rbtrendcontext.cpp 339 to 363), never across a
 *   Carrottus GPU call. collect (243 to 284), retire (365 to 384) and
 *   forget take the same lock; collect runs the release functions outside
 *   it. [CHANGED] Today reserve doubles the queue under the lock (a malloc,
 *   a move of every entry, a free: O(live objects), which a worker's create
 *   would make the drawing thread's submit or collect wait through). The
 *   build reads the capacity needed under the lock, allocates the new
 *   storage unlocked, copies the entries from release_head on into it and
 *   swaps under the lock (again if another thread grew it meanwhile), and
 *   frees the old storage unlocked: the hold is the copy of what waits,
 *   once per doubling (T6).
 * - [CHANGED] The binding layouts' cores: instance->binding_layout_cores
 *   (rbtrend_internal.hpp 337, a std::vector) and each core's holders
 *   (rbtrend_internal.hpp 1299 on), written by a layout's create
 *   (rbtrend_binding_layout_core_acquire, rbtrendpipeline.cpp 592 to 651),
 *   by a set's create (1920) and by the release of a layout or set
 *   (rbtrend_binding_layout_core_release, 57 to 80), which runs inside
 *   collect on the thread using the instance. Today plain data under the
 *   one-caller rule. The build adds one std::mutex to the instance,
 *   binding_layout_mutex, guarding the vector and every core's holders, a
 *   leaf: never held with release_mutex, never across a Carrottus GPU call
 *   or an allocation: the vector grows as the release queue does (new
 *   storage allocated unlocked, the pointers copied and swapped under the
 *   lock, again if it grew meanwhile, the old storage freed unlocked).
 *   - acquire: under the lock, look for a core of the same bindings and
 *     take a hold of it. None: let go, make the Carrottus GPU layout
 *     (crgpu_descriptor_set_layout_create(), the driver's work, unlocked),
 *     take the lock again and look again; another thread's core made
 *     meanwhile is taken and the new layout destroyed
 *     (crgpu_descriptor_set_layout_destroy(), unlocked), so two layouts of
 *     the same bindings still share one core, which a set's fit to a
 *     pipeline compares (rbtrend_binding_set_fits, rbtrend_internal.hpp
 *     1654); else the new core is pushed, holders 1.
 *   - a set's create: its ++holders under the lock.
 *   - release: under the lock, --holders and, at 0, the core taken off the
 *     vector; then, unlocked, its pools and layout destroyed and it freed.
 *     A core whose holders reach 0 has no layout or set left, so no other
 *     thread reaches it (its pools, its free sets).
 *   - [CHANGED] order in the two layout creates: the destroy's retire is
 *     promised (rbtrend_instance_reserve_release) and, from shaders, the
 *     names and blocks copied before the core is acquired, so nothing after
 *     the acquire fails. A failed acquire (its calloc, the Carrottus GPU
 *     layout, the vector's growth) gives the promise back
 *     (rbtrend_instance_unreserve_release) and destroys the layout, its
 *     core NULL, so its destructor releases nothing. A failed create then
 *     never lets go of a core that had pools, and a create's thread never
 *     calls crgpu_descriptor_pool_destroy(), which S100 doesn't let overlap
 *     (asserted in Debug, T4). Today
 *     the promise follows the acquire (rbtrendpipeline.cpp 690 to 700) and
 *     the blocks follow both (1560 to 1650, the unreserve at 1648).
 *   - A core's pools, free sets and counts (pools, pool_count,
 *     sets_in_last_pool, free_sets, free_set_count) stay the instance's
 *     caller's: written by a set's create and release only, never by the
 *     six creates; no lock.
 * - [CHANGED] instance->next_serial (rbtrend_internal.hpp 193, 371 to
 *   373): taken by rbtrend_sampler_create() (rbtrendimages.cpp 1962) and by
 *   buffer, view and TLAS creates on the instance's caller; a
 *   std::atomic<uint64_t>, taken with a relaxed fetch_add. It names a
 *   handle among the instance's, so only uniqueness matters, which any
 *   order keeps.
 * - [CHANGED] The Debug overlap check (instance->entered,
 *   rbtrend_internal.hpp 355): the six creates no longer open it
 *   (RBTREND_ENTER at rbtrendpipeline.cpp 806, 963, 1336, 1478, 1548;
 *   rbtrendimages.cpp 1949). They open a second guard of the instance,
 *   making (an rbt_shared_overlap, src/rbtoverlap.hpp), as RBT_ROLE_SHARE,
 *   and rbtrend_instance_destroy() opens it as RBT_ROLE_ALONE in a block of
 *   its own around the wait for the GPU, closed before the instance's
 *   destructor runs (the entry's own destructor writes the guard, which must
 *   not outlive the instance's memory): any number of creates overlap each
 *   other unreported, and a create and the instance's destroy overlapping
 *   during that wait are reported. A create entering after it, during the
 *   destructor, is a use of freed memory, which no guard in the instance can
 *   catch. Present in every build, read in Debug
 *   only, as entered is. Every other call still opens entered as before, so
 *   two of the instance's calls overlapping are still reported.
 * - [CHANGED] Placement: next_serial, binding_layout_mutex and making,
 *   which workers write, sit on 128-byte lines of their own in
 *   rbtrend_instance_t, apart from desc, submit_serial, frame_index and
 *   entered, which the drawing thread reads and writes (CONVENTIONS.md, no
 *   two writers on a line).
 * - [CHANGED] Three internal comments that become false, rewritten with
 *   the guards: rbtrend_internal.hpp 333 to 336 (the cores "written only by
 *   the thread using the instance"), 1293 to 1297 (holders needing no
 *   lock) and 365 to 370 (next_serial "called by a creation, which the
 *   instance's one caller at a time makes").
 * - Allocation: each create allocates with malloc and in-place
 *   construction, as today (thread-safe in every C runtime the workspace
 *   targets); and through Carrottus GPU, the caller's CR_ALLOCATOR, which
 *   S100 says is then called from several threads at once.
 * - Errors: each writes only its own out_error, a per-call struct.
 *
 * ---------------------------------------------------------------------------
 * Each Carrottus GPU call, inside S100's words
 * ---------------------------------------------------------------------------
 *
 * S100's draft, version 5: its @par Threads, "[ADDED] The device's
 * pipeline-making calls" (lines 87 to 130), and the layout destroy's
 * Thread: line (250 to 265).
 *
 * On a create's thread, nothing but S100's ten calls:
 * - crgpu_shader_module_create() (rbtrendpipeline.cpp 328),
 *   crgpu_descriptor_set_layout_create() (639), crgpu_graphics_pipeline_create()
 *   (1247), crgpu_compute_pipeline_create() (1425), crgpu_sampler_create()
 *   (rbtrendimages.cpp 1981): S100 87 to 98, "each may overlap any call on
 *   the same device ... except crgpu_device_destroy()".
 * - On a failure, the destroy of what the call made: the module (43), a
 *   pipeline (47, 54), the sampler (rbtrendimages.cpp 269), a new
 *   descriptor set layout never handed out (77, and the one destroyed when
 *   another thread's core of the same bindings is found): S100's five
 *   destroys, each of an object no other call is using.
 * - Never crgpu_descriptor_pool_destroy() (the order above).
 *
 * On the thread using the instance, while a create runs:
 * - Every recording, submission (rbtrendcontext.cpp 147), fence wait and
 *   read (178, 190, 251), present, resize, trim and every other call: S100
 *   94, "every other device call", with the creates overlapping them.
 * - A set's create and update on a layout a running pipeline create names:
 *   crgpu_descriptor_pool_create() (129), crgpu_descriptor_set_create() (157),
 *   crgpu_device_update_descriptor_sets() (1854): S100 101 to 106 ("a
 *   pipeline create naming a layout may overlap crgpu_descriptor_set_create()
 *   and crgpu_device_update_descriptor_sets() with sets of that layout"),
 *   the pool's create a device call S100 94 covers.
 * - collect's releases (inside next_frame, wait_idle and each submission):
 *   crgpu_shader_module_destroy(), the pipeline destroys,
 *   crgpu_sampler_destroy() (43, 47, 54; rbtrendimages.cpp 269), each of an
 *   object destroyed by the caller, which no running create reads (above):
 *   S100's destroys. crgpu_descriptor_pool_destroy() and
 *   crgpu_descriptor_set_layout_destroy() of a core with no holder left (73,
 *   77): no create names that layout, since a create's layout holds its
 *   core (S100 257 to 260: "no pipeline create or descriptor set create
 *   naming it"); the pool's destroy a device call.
 * Nothing falls outside S100's words; nothing needs a lock S100 lacks.
 *
 * The overlap checked against each call the card names: next_frame (a fence
 * wait, collect), compile (records into the frame's memory; the render
 * target pool; Rend's own lazily made pipelines, under the instance), submit
 * (the queue, the serial under release_mutex, collect), trim (the render
 * target pool), resize (a texture's or swap chain's images), and the
 * blocking calls (next_frame, wait_idle, a readback, a swap chain's resize
 * and destroy): none reads or writes what a create writes but the queue and
 * the cores, each under its lock, and none holds a lock while it blocks.
 * rbtrend_instance_destroy() is the one call excluded. No call can't keep it.
 *
 * ---------------------------------------------------------------------------
 * ABI
 * ---------------------------------------------------------------------------
 *
 * None, read against rabbittus/abi.txt: the six declarations (697, 698,
 * 732, 764, 854, 858) and every struct and enum stay as they are; only
 * comments change. rbtrend_instance_t (a new mutex and guard, an atomic
 * serial) is private (src/render/rbtrend_internal.hpp). Before 1.0 nothing
 * here freezes but what 1.0 freezes anyway; the Thread: lines become part
 * of the contract at 1.0, where narrowing them would be a break.
 *
 * ---------------------------------------------------------------------------
 * Tests (none runs now; each with where it is first seen failing)
 * ---------------------------------------------------------------------------
 *
 * [ADDED] to rabbittustests first, so the gate reaches them (CONVENTIONS.md,
 * "Thread rules", Tests: a two-thread test runs in every build, so -tsan
 * runs it): rabbittustests-linux-vulkan-asan and -tsan configure, build and
 * test presets (carrottus' sanitize flags, as the README's hand-made build),
 * and LABELS threads on rbtrend_gpu_tests (which already starts threads:
 * test_view_sets_across_lists' pool) and on T2's and T4's executables, so
 * ./check.sh --thread-census over the suite passes.
 *
 * T1. [ADDED] rbtrend_gpu_tests.c, test_concurrent_pipelines (C, its
 *     threads Rabbittus Jobs' pool, as test_view_sets_across_lists): 8
 *     workers, fixed rounds. In round n each worker makes shaders from the
 *     suite's packages, layouts by hand and from shaders (every worker the
 *     same bindings: the cores' find-or-make race each round), samplers,
 *     graphics and compute pipelines, and destroys round n-2's. The calling
 *     thread, meanwhile, uses round n-1's (handed over at round n-1's
 *     scheduler.wait, destroyed only after round n's): frames, records,
 *     compiles, submits draws and dispatches, creates, updates and destroys
 *     binding sets of their layouts, trims the render targets, waits idle.
 *     One worker creates on a second instance of the device throughout.
 *     Checks: every result; a set of one worker's layout bound with another
 *     worker's pipeline of the same bindings compiles (one core); pixels
 *     against the suite's values. Under TSan (Debug and Release), no report,
 *     once with MESA_SHADER_CACHE_DISABLE=true; no swap chain (card S37).
 *     [ADDED] The suite's runs fail on either guard's overlap line ("one
 *     caller at a time", "its header says which calls may overlap"; a ctest
 *     FAIL_REGULAR_EXPRESSION, beside the presets and labels; no test of the
 *     suite prints either today), so the creates no longer opening the
 *     instance's guard is checked, not read by eye. First seen failing:
 *     today, on Vulkan, TSan on the cores and next_serial (no timing needed),
 *     and in Debug the overlap line whenever a worker's create meets the
 *     calling thread inside (timing-dependent: a wait runs ranges not yet
 *     started on its own thread); after the build, the lock taken out by
 *     hand, TSan on the cores again.
 * T2. [ADDED] rabbittustests, rbtrend_concurrent_hold_tests.cpp, its own
 *     executable and TIMEOUT 300: C++ for its threads and atomics
 *     (rabbittus/CLAUDE.md, "Tests"), calling the C API only. Its own crgpu
 *     instance, device and Rend instance, with a CR_ALLOCATOR whose one-shot
 *     gate, armed while the calling thread waits and nothing else runs,
 *     stops the k-th allocation after arming (k the last Carrottus GPU makes
 *     in the create, counted by an ungated run first, its objects destroyed
 *     and collected, the layouts' bindings different from the gated run's),
 *     marks a flag and spins until released. A worker makes the object and
 *     marks "returned"; the calling thread waits for either flag (returned
 *     first is a failure: the gate never fired), then runs next_frame, a
 *     compile and submit, a binding set's create and destroy, and wait_idle's
 *     releases, each returning while the worker is held; then releases it,
 *     whose create succeeds. Each of the six creates. On Vulkan every one of
 *     them reaches the allocator only inside its Carrottus GPU call (Rend
 *     allocates with malloc; no driver is given the allocator): after the
 *     native object for a module, a pipeline and a layout
 *     (crgpuvulkanshader.c 260, 742, 875; crgpuvulkandescriptors.c 262),
 *     before it for an unnamed sampler (99). So the gate holds the worker
 *     inside the Carrottus GPU call, not mid-compile: enough to show no Rend
 *     lock spans the call. First seen failing: by hand, after the build,
 *     binding_layout_mutex held across the layout create (a hang, the
 *     timeout); today it passes but for the Debug overlap line.
 * T3. [ADDED] rabbittus tests/rbtoverlap_tests.cpp, test_making_guard
 *     (Debug, and Debug under TSan; the file skips its checks outside
 *     Debug): an rbt_shared_overlap entered SHARE by 8 threads at a barrier,
 *     no report; ALONE entered while one is inside, one report, and the
 *     other way round, one; an rbt_overlap entered by two threads at once,
 *     one: a real overlap still caught beside the allowed ones. Passes today;
 *     seen failing by hand, the creates' role made ALONE. The wiring
 *     (rbtrend_instance_destroy() opening making ALONE) is read in the diff:
 *     a test would have to overlap a destroy, which is undefined.
 * T4. [ADDED] rabbittustests, rbtrend_concurrent_allocfail_tests.c, its own
 *     executable as rbtrend_readback_allocfail_tests: each create, every
 *     allocation of ours failed in turn by rabbittus' injector (on the
 *     thread that opened its region; off under any sanitizer, so outside
 *     TSan), the layout creates swept twice, with bindings no core has (the
 *     make path: calloc, the Carrottus GPU layout, the cores' growth) and
 *     with a core alive. Each failed call returns its failure, hands back
 *     NULL and leaves nothing live: a layout of the same bindings made after
 *     shares the first one's core (a set of one fits a pipeline of the
 *     other), every survivor's destroy releases at wait_idle. It checks the
 *     unfailed region counted allocations (counts.made > 0) and the failed
 *     ones failed, else fails (the injector's glibc path is still "Written,
 *     not compiled" in rbtarchive_allocfail.h 38 to 40, corrected with it).
 *     Passes today: the reorder's hazard (a create dropping the last holder
 *     of a core with pools) needs another thread releasing the other holders
 *     mid-create, which the injector can't make. The build asserts it in
 *     Debug instead: a core released from a create's failure path has
 *     pool_count 0 (an internal invariant, not the caller's input).
 * T5. Unchanged and run: the misuse harness and test_destroyed_handles (the
 *     stale-handle lines stay), test_frame_allocations, the suite whole under
 *     validation, judged against today's baseline (A101's ten
 *     WARNING-Shader-OutputNotConsumed, owed_builds_20_a106_record.md);
 *     --thread-census over rabbittustests' build.
 * T6. [ADDED] A measurement, not a gate (CONVENTIONS.md, "Measured, not
 *     assumed"): rabbittustests, tools/rbtrend_concurrent_bench.cpp, built
 *     not registered: the drawing thread's frame CPU time, median, minimum
 *     and maximum after a warm-up, with no workers and with 8 making
 *     pipelines (Mesa's cache off), Release, RADV, with and without the
 *     validation layer. Where it moves, a profile (perf) says which wait.
 *     Numbers in RBTREND_TODO.md item 74 and the build's record.
 * D3D12 and Metal: T1, T2, T4 and T6 Not verified yet; they run at a Windows
 *     pass when the user calls one (X65) and at the Mac's pass. On Metal the
 *     creates' autorelease pools are S100's (its T6).
 *
 * ---------------------------------------------------------------------------
 * Compared
 * ---------------------------------------------------------------------------
 *
 * - Vulkan: vkCreateGraphicsPipelines, vkCreateComputePipelines,
 *   vkCreateShaderModule, vkCreateDescriptorSetLayout and vkCreateSampler
 *   name no externally synchronized parameter but a pipelineCache, which
 *   neither layer passes. S100 quotes the specification. Whether RADV,
 *   Mesa's cache or the validation layer serialize a compile against a
 *   submission is not documented there: T6 measures it (Not verified yet).
 * - D3D12: the device is free-threaded ("CPU Efficiency", DirectX-Specs):
 *   CreateGraphicsPipelineState from any thread while others record and
 *   execute. Not verified yet. S100's Q3 b (approved) puts a lock around
 *   the root signature's serialization: it orders creates among themselves
 *   only; no drawing call takes it.
 * - Metal: Apple states no Objective-C thread safety for MTLDevice; its
 *   Swift declaration is Sendable (S100's record). newRenderPipelineState has
 *   an asynchronous form (a completion handler on a thread of Metal's),
 *   which neither layer uses: a create here blocks its own caller's
 *   thread, and Rend calls no caller back. Not verified yet.
 * - Hazel: .refs/ missing on the desktop (2026-12-22), so not compared.
 * - A caller-side alternative, a thread that holds the instance for the
 *   compile, is what the card replaces: it would still stop the drawing
 *   thread for the compile's length.
 */
