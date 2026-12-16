/*
 * rbtrend_readback_draft.h - Rend's read-back by request: a texture's
 * region copied into memory the CPU reads, recorded in a command list with
 * the frame that drew it, and read on a later frame once the GPU has run
 * it, never waited for (card A83 in the workspace's DECISIONS.md).
 *
 * DRAFT, version 1 (2026-11-29), for the user's approval (card X21: a new
 * public item in Rabbittus). APPROVED by the user 2026-11-29, version 1 as
 * written (card A83 a; RBTREND_TODO.md item 69). Not built. Written unattended on the Mac
 * (Apple M5 Pro); why, and which build stopped for it, is card A83's.
 *
 * What it is for: a caller that renders several windows from one render
 * context takes a picture of one image (a thumbnail at a save, a
 * screenshot, a test's pixels) without stalling the others: the copy asked
 * for with one frame, read on a later one, never waited for. Rend today has
 * rbtrend_texture2d_get_data() (include/render/rbtrendimages.h, 288), which
 * records the copy, submits it and waits for it before returning: "A
 * readback blocks its caller" (rbtrendimages.h, 19). Over it, every such
 * picture costs the render context a copy's round trip; around it, a
 * caller would reach past Rend to Carrottus GPU's copy and fence for
 * something any caller of Rend may want. So a draft here.
 *
 * Read against include/render/rbtrendimages.h (the texture calls,
 * rbtrend_texture2d_get_data()), include/render/rbtrendcommands.h (the
 * command list's commands and their rules), include/render/rbtrendcontext.h
 * ("Destroying", "Threads", frames in flight, the upload batch a readback
 * submits), include/render/rbtrendbuffers.h ("Where a buffer is kept"),
 * ../carrottus/include/crgpu.h (CRGPU_MEMORY_KIND_READBACK, the copy from
 * a texture to a buffer, fences); rabbittus ed13f5e, 0.3, untagged.
 *
 * Compared:
 *   - D3D12: CopyTextureRegion into a buffer on a READBACK heap, in the
 *     frame's command list; Map once the fence the submission signals has
 *     passed (Microsoft's "Readback data using heaps"). Rows padded to
 *     D3D12_TEXTURE_DATA_PITCH_ALIGNMENT (256).
 *   - Vulkan: vkCmdCopyImageToBuffer into a HOST_VISIBLE buffer, after a
 *     barrier from the image's layout; read once the submission's fence or
 *     timeline value is reached (invalidate if not HOST_COHERENT).
 *   - Metal: an MTLBlitCommandEncoder's copyFromTexture:toBuffer: into a
 *     shared-storage buffer; read in the command buffer's completed
 *     handler, or once its status is completed.
 *   - Hazel (2025 renderer, .refs/HazelRenderer2025/Hazel/Hazel):
 *     Image2D::CopyToHostBuffer (Renderer/Image.cpp, 247) waits as
 *     rbtrend_texture2d_get_data() does; SceneRenderer copies into a
 *     read-back image in the frame's own command buffer
 *     (Renderer/SceneRenderer.cpp, 1356 and 3392) for the editor to read a
 *     frame later - this draft's shape, as a Rend object.
 *   - Unreal's FRHIGPUTextureReadback (EnqueueCopy, IsReady, Lock): the
 *     same request, poll, read.
 *
 * ABI: additions only (a handle, three calls, one command type appended to
 * RBTREND_COMMAND_TYPE and its member in the command's union, inside the
 * padded size: rbtrendcommands.h's "a new command is a new
 * RBTREND_COMMAND_TYPE inside the fixed size #_params is padded to"); no
 * existing declaration changes. RBT_RESULT_NOT_FOUND (rbtcore.h, 178) is
 * reused for "not ready yet"; no result code added.
 *
 * Tests (rabbittustests' GPU suite, every adapter, every validation mode,
 * warnings fatal): a
 * texture cleared to a colour, the copy recorded and submitted, the read
 * NOT_FOUND before rbtrend_instance_next_frame() has seen the submission
 * done and the colour after, the call never waiting (timed against a
 * submission held by a fence); a second copy recorded before the first is
 * read replacing it; a region at an offset; every format a render target
 * takes, rows tightly packed whatever the API's row pitch; the readback
 * destroyed with its copy in flight (no validation message); a readback too
 * small for the region refused at the record; the nth-failure sweep over
 * rbtrend_readback_create(); a lost device reported by the read.
 */

#include <rbtrend.h>

#if __cplusplus
extern "C" {
#endif // __cplusplus

/*
 * [ADDED] A readback: memory the CPU reads, holding one copy of a texture's
 * region at a time. Why it earns its place: the one way to take a picture
 * of a frame without stalling the render context that draws every window
 * (a thumbnail, a screenshot, a test's pixels), on every backend.
 *
 * Thread: as every Rend object (rbtrendcontext.h, "Threads"): used by one
 * caller at a time with everything else of its instance; the destroy may
 * overlap calls on other handles.
 */
typedef struct rbtrend_readback_t *rbtrend_readback;

/*
 * [ADDED] Makes a readback able to hold [size] bytes of copied texels
 * (tightly packed rows of the region's format), in memory the CPU reads
 * (CRGPU_MEMORY_KIND_READBACK, the API's row pitch padding kept inside
 * Rend: what the caller reads is tightly packed).
 *
 * @return RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT for a NULL instance or
 *         out_readback, or a size of 0; RBT_RESULT_OUT_OF_MEMORY; or the code
 *         for Carrottus GPU's result if the buffer can't be made.
 */
RBT_RESULT rbtrend_readback_create(rbtrend_instance instance, uint64_t size, rbtrend_readback *out_readback,
                                   RBTREND_ERROR *out_error);

/*
 * [ADDED] Destroys a readback. Its copy may still be in flight: its memory
 * is released as a destroyed buffer's is (rbtrendcontext.h, "Destroying").
 * NULL does nothing.
 */
void rbtrend_readback_destroy(rbtrend_readback readback);

/*
 * [ADDED] The command (appended to RBTREND_COMMAND_TYPE, its parameters a
 * new member of RBTREND_COMMAND's union):
 *
 *   RBTREND_COMMAND_COPY_TO_READBACK: copies `_texture`'s region
 *   (`_mip_level`, `_array_layer`, `_x`, `_y`, `_width`, `_height`, on the
 *   format's block as rbtrend_texture2d_get_data()'s) into `_readback`,
 *   outside a pass, after the passes that wrote the texture in the same
 *   list (the texture moved to a copy source and back as a pass's target
 *   is). A copy recorded into a readback whose last copy hasn't been read
 *   replaces it: the read then waits for the newer. Refused at the send's
 *   compile (rbtrend_command_list_compile()) with RBT_RESULT_INVALID_ARGUMENT
 *   for a region larger than the readback's size, or outside the texture.
 *
 *   struct {
 *       rbtrend_texture2d _texture;
 *       rbtrend_readback _readback;
 *       uint32_t _mip_level, _array_layer;
 *       uint32_t _x, _y, _width, _height;
 *   } _copy_to_readback;
 */

/*
 * [ADDED] Reads the copy last recorded into [readback], once the GPU has
 * run the submission that holds it; never waits.
 *
 * @param[out] out_data   The region's texels, tightly packed rows, top to
 *                        bottom. Never NULL.
 * @param[in]  data_size  Exactly the region's bytes.
 * @return RBT_RESULT_OK, the copy read (a later read of the same copy
 *         reads it again); RBT_RESULT_NOT_FOUND when no copy was recorded,
 *         or its submission hasn't run yet (a caller tries again on a later
 *         frame: Rend learns a submission has run at
 *         rbtrend_instance_next_frame() or _wait_idle()), @p out_data not
 *         written; RBT_RESULT_INVALID_ARGUMENT for a NULL readback or data,
 *         or a size that isn't the region's; RBT_RESULT_REND_DEVICE_LOST
 *         after a lost device.
 */
RBT_RESULT rbtrend_readback_read(rbtrend_readback readback, void *out_data, uint64_t data_size,
                                 RBTREND_ERROR *out_error);

#if __cplusplus
}
#endif // __cplusplus
