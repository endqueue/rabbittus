/*
 * rbtrend_buffer_write_after_draft.h - rbtrend_buffer_write_after()'s two
 * sentences that can't both hold on a staged buffer (card A81).
 *
 * APPROVED 2026-11-26 with the user: option a, staging apart (card A81).
 * BUILT 2026-11-26 on Fedora (Vulkan): RBTREND_TODO.md item 61.
 * DRAFT, 2026-11-25, version 1, for the user's approval. Nothing built:
 * the code and the test are as they were. Not in any target, not
 * compilable. Written on the ThinkPad X1 Yoga (Fedora 44) by
 * prompts/x1_yoga_fixes_fedora.md, item 9, against Rabbittus 55d5ae5,
 * read 2026-11-25: include/render/rbtrendbuffers.h
 * (rbtrend_buffer_write_after(), its comment from "@p last_reader is the
 * serial" to its @return), src/render/rbtrendbuffers.cpp
 * (rbtrend_buffer_store_create(): staged by unified_memory and
 * device_mappable_memory; rbtrend_buffer_store_write_staging();
 * rbtrend_buffer_store_uploads_submitted(); rbtrend_buffer_write_after()),
 * src/render/rbtrendcopies_internal.hpp, and card A62's decision
 * (RBTREND_TODO.md item 61).
 *
 * ===========================================================================
 * 1. What fails, and why
 * ===========================================================================
 *
 * rabbittustests' test_buffer_write_after, on llvmpipe (Mesa 26.2.6, LLVM
 * 22.1.8): 22 checks a run, the same in every mode (the catch-up's
 * gpu.llvmpipe.Debug.plain.log and this run's). At frames 1 and 2 the
 * write of the slot entering the ring is refused:
 *
 *   bytes 192 to 239 of the buffer "slot pool" are still being copied to
 *   the device by submission 1 (an earlier write of them, bytes 0 to 383),
 *   which hasn't finished (the GPU has finished 0); nothing written
 *
 * and slots 4 and 5 then draw black. The Iris Xe passes the same test.
 *
 * - The pool is created with initial_data (bytes 0 to 383). On llvmpipe
 *   it is staged: Carrottus GPU's Vulkan backend sets unified_memory for
 *   VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU alone (crgpuvulkancontext.c),
 *   and a CPU device isn't one, so the store gets DEVICE memory and a
 *   staging buffer. On ANV (integrated) it is written in place, nothing
 *   staged. The first submission copies bytes 0 to 383 from the staging
 *   buffer; the range joins copies_in_flight at serial 1.
 * - At frame 1 the test writes slot 4 (bytes 192 to 239), naming 0 as
 *   last_reader: no submission has read slot 4. The first check passes
 *   (0 is finished). The second finds the copy of bytes 0 to 383 in
 *   submission 1, unfinished, and refuses.
 * - The header says both:
 *     "on a buffer with a staging copy, [the write is refused] while
 *     Rend's copy of an earlier write of any of those bytes is in a
 *     submission that hasn't finished", and
 *     "A caller that names only submissions of frames
 *     rbtrend_instance_next_frame() has waited for, or reads
 *     rbtrend_instance_get_completed_submission() before choosing the
 *     bytes, is never refused."
 *   The test is the second sentence's caller (it names 0 for a slot
 *   never drawn), and the first sentence refuses it. They can't both
 *   hold on a staged buffer.
 * - The same caller is refused on llvmpipe and accepted on ANV. Rabbittus'
 *   device differences are performance tuning, never behaviour (the
 *   workspace CLAUDE.md, "Architecture"); staging by unified_memory is
 *   that tuning. So the refusal, not the test, is at fault.
 *
 * What the second check protects. It fires only when last_reader is below
 * the serial of the copy in flight: were last_reader at or above it, that
 * serial would be unfinished and at most last_reader, and the first check
 * would have refused already. So it fires exactly when the caller has said
 * the copying submission doesn't read those bytes. What is then at stake
 * is the copy itself: it reads the staging buffer's bytes on the GPU while
 * the write would change them on the CPU. The device bytes it writes are
 * read by no submission before the next submission that uses the buffer,
 * which copies the new write's range again first. So nothing anyone reads
 * is wrong, but the host's write and the device's read of the same staging
 * bytes are unsynchronised (Vulkan's memory model: a data race, the values
 * the copy reads undefined), which a real fix shouldn't rest on.
 *
 * ===========================================================================
 * 2. The options (card A81)
 * ===========================================================================
 *
 * a. Rend keeps the promise, staging apart (recommended). A write whose
 *    bytes a copy in flight still reads is staged in a block of its own
 *    (as a WRITES_ONCE store's every write is, rbtrend_buffer_store_write_
 *    own()), not into the shared staging buffer, so the copy in flight
 *    reads what it read before and nothing races. The refusal for Rend's
 *    copies goes; copies_in_flight stays, now to choose where a write is
 *    staged. The uploads list learns ranges of two sources: a range
 *    staged apart is copied after the staging ranges it overlaps, and a
 *    later staging write over it is staged apart too until it has been
 *    submitted (so the list's order stays the write order wherever bytes
 *    overlap). Cost: one upload buffer, and its retire, per such write,
 *    which a ring meets in its first frames after initial_data, or after
 *    a large write, never in its steady state. Out of memory for that
 *    block is RBT_RESULT_OUT_OF_MEMORY, which the call returns already.
 *
 * b. Rend keeps the promise, writing in place. The refusal for Rend's
 *    copies goes, and nothing else changes: the copy in flight may read
 *    the new bytes into device bytes nobody reads (section 1). Simplest
 *    (copies_in_flight and card A62's reserve go too), but it rests on an
 *    unsynchronised host write to memory the GPU is reading, which every
 *    API leaves undefined.
 *
 * c. The promise narrowed: a caller must also wait for Rend's copies. To
 *    hold on every device, as it must, Rend would refuse on an unstaged
 *    buffer too, after a write it never copied (tracking copies that don't
 *    exist), or give the caller a serial of Rend's copies to wait for (a
 *    new call, and a staging decision leaking into the caller's code). A
 *    ring that names waited-for frames, the header's own example, would
 *    then wait a frame on start for its initial_data on every device.
 *
 * Recommendation: a. It is the only option with no race and no behaviour
 * that differs by device; its cost falls on the rare write, not the frame.
 *
 * ===========================================================================
 * 3. The contract under a ([CHANGED]; nothing ADDED or REMOVED)
 * ===========================================================================
 *
 * No signature, struct, enum or result changes: no ABI break, and abi.txt
 * is unchanged. Only rbtrend_buffer_write_after()'s comment:
 */

/**
 * [CHANGED] from "The write is refused with RBT_RESULT_REND_IN_USE, and
 * nothing is written, while rbtrend_instance_get_completed_submission() is
 * below it; and on a buffer with a staging copy, while Rend's copy of an
 * earlier write of any of those bytes is in a submission that hasn't
 * finished." Why: the second clause refused the header's own promised
 * caller on staged devices alone (section 1).
 *
 * @p last_reader is the serial of the last submission that may read any of
 * the bytes from @p offset to `offset + data_size - 1`
 * (rbtrend_instance_get_last_submission() when it was made), or 0 if no
 * submission has read them. The write is refused with
 * RBT_RESULT_REND_IN_USE, and nothing is written, while
 * rbtrend_instance_get_completed_submission() is below it. A caller that
 * names only submissions of frames rbtrend_instance_next_frame() has
 * waited for, or reads rbtrend_instance_get_completed_submission() before
 * choosing the bytes, is never refused, on any device. The check reads the
 * fence only when @p last_reader is past the last finished serial the
 * instance has seen. On a buffer with a staging copy, a write of bytes
 * Rend is still copying from an earlier write is staged apart from them,
 * so that copy is never changed under it.
 *
 * @return [CHANGED] RBT_RESULT_REND_IN_USE "if submission @p last_reader
 *         hasn't finished (the message names the bytes, the serial and the
 *         latest finished)"; the clause "or Rend's copy of an earlier write
 *         of any of the bytes is in a submission that hasn't" removed. The
 *         rest as it is.
 */
/* RBT_RESULT rbtrend_buffer_write_after(...);  unchanged */

/*
 * ===========================================================================
 * 4. Tests
 * ===========================================================================
 *
 * - test_buffer_write_after (rabbittustests), unchanged: its 22 on
 *   llvmpipe go to 0 once a is built.
 * - test_buffer_write_after_initial, new, failing on every device before
 *   the change: a STORAGE buffer on the bare device (no
 *   CRGPU_FEATURE_DEVICE_MAPPABLE_MEMORY), which is staged on ANV too (as
 *   test_buffer_write_after_staged uses it), created with initial_data,
 *   one submission, then written naming 0 at once. The completed serial is
 *   read before and after the write; if the submission had finished in
 *   between, the test says "not exercised", not passed. Then a readback
 *   of the whole buffer after the next submission: the new bytes where
 *   written, initial_data everywhere else.
 * - rbtrendcopies_tests (rabbittus, headless): the uploads list with
 *   ranges of two sources, overlapping writes in both orders, each list
 *   checked against a byte-by-byte model of the writes.
 * - test_frame_allocations unchanged: a ring's steady state stages in
 *   place and allocates nothing.
 *
 * ===========================================================================
 * 5. Compared
 * ===========================================================================
 *
 * - The platform APIs. Vulkan, D3D12 and Metal all leave a host write to
 *   memory the device is reading undefined (Vulkan's memory model's data
 *   races; D3D12's upload heaps, written by the CPU only while no
 *   unfinished command list reads them; Metal's shared storage, the same
 *   rule under its completion handlers). None refuses it: keeping a
 *   staging byte unwritten while a copy reads it is the caller's job, and
 *   Rend is that caller for its own copies.
 * - Industry practice. Upload managers hand each write fresh staging
 *   memory from a ring or a pool of chunks and reclaim them by fence, so a
 *   write never meets a copy of its own staging bytes in flight; option a
 *   is that for the rare write that would, keeping the one buffer for
 *   the rest.
 * - Hazel: its copy (.refs/HazelRenderer2025) isn't on this machine, so
 *   that comparison is owed, not made from memory (the workspace
 *   CLAUDE.md, "External references").
 */
