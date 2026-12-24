#ifndef RBTREND_TRANSIENT_INTERNAL_HPP
#define RBTREND_TRANSIENT_INTERNAL_HPP

/* Internal header — never included outside rabbittus/src/render/.
 *
 * An instance's transient memory (render/rbtrendtransient.h): mapped
 * CRGPU_MEMORY_KIND_UPLOAD buffers, handed out front to back, one run of
 * them for each frame in flight. Nothing is tracked for a span. A frame's
 * chunks are rewound together when rbtrend_instance_next_frame comes round to
 * that frame index again, which is after it has waited for everything
 * submitted in that frame. */

#include "render/rbtrendcontext.h"
#include "render/rbtrendtransient.h"

#include <crgpu.h>

#include <vector>

struct rbtrend_transient_chunk {
	/* Vertex, index and transfer source usage, mapped for as long as it
	 * exists. Never NULL in a chunk that is in a frame's list. */
	crgpu_buffer buffer{nullptr};
	uint8_t *mapped{nullptr};
	uint64_t size{0};
	/* The first byte not handed out. */
	uint64_t write_offset{0};
	/* Made for one span larger than the arena's chunk size: destroyed when
	 * its frame is rewound, where an ordinary chunk is kept and used again. */
	bool dedicated{false};
};

struct rbtrend_transient_frame {
	std::vector<rbtrend_transient_chunk *> chunks;
	/* Where the next ordinary span looks first: an index into chunks, or
	 * past its end. Chunks before it are done with for this frame; those
	 * after it are untouched, or dedicated and so full. */
	size_t current{0};
	/* Goes up each time the frame is rewound, and a span carries the value
	 * it was taken under: a span of an earlier turn of this frame index is
	 * told apart from a live one. Starts at 1, so a zeroed span is never
	 * live. */
	uint64_t epoch{1};
};

struct rbtrend_transient_arena {
	rbtrend_transient_frame frames[RBTREND_MAX_FRAMES_IN_FLIGHT];
	/* Bytes in every chunk that exists, in every frame. */
	uint64_t allocated{0};
};

/* Before a submission: Carrottus GPU's flush over everything written in the
 * current frame so far. All of it each time, not what is new since the last
 * submission, because a span may be written after a submission that didn't
 * read it. */
CR_RESULT rbtrend_transient_arena_flush(rbtrend_instance instance);

/* From rbtrend_instance_next_frame, once it has waited for the GPU to finish
 * what was submitted the last time the now current frame index was current:
 * takes back every span taken then. */
void rbtrend_transient_arena_begin_frame(rbtrend_instance instance);

/* From the instance's destructor, after the wait for the GPU. */
void rbtrend_transient_arena_destroy(rbtrend_instance instance);

/* Whether [span] was taken in the instance's current frame and is still
 * live. [who] names the command, for the message. */
bool rbtrend_transient_span_valid(
    rbtrend_instance instance,
    const RBTREND_TRANSIENT_SPAN *span,
    const char *who);

/* rbtrend_transient_allocate for staging an upload, which has a buffer of
 * its own to fall back on: false, printing nothing, if the instance has no
 * transient memory or the span would pass transient_memory_limit. The span's
 * chunk is a copy source, and its bytes are flushed by the submission that
 * reads them, which is in the current frame. */
bool rbtrend_transient_allocate_staging(
    rbtrend_instance instance,
    uint64_t size,
    uint64_t alignment,
    RBTREND_TRANSIENT_SPAN *out_span);

/* The Carrottus GPU buffer [span] lies in, at its _offset, for a command
 * list to bind a range of: nothing is made for a span, whatever its offset
 * or the stride it is read at (card A84). [span] has passed
 * rbtrend_transient_span_valid. */
static inline crgpu_buffer rbtrend_transient_span_buffer(const RBTREND_TRANSIENT_SPAN *span) {
	return ((const rbtrend_transient_chunk *)span->_chunk)->buffer;
}

#endif // RBTREND_TRANSIENT_INTERNAL_HPP
