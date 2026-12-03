#ifndef RBTREND_COPIES_INTERNAL_HPP
#define RBTREND_COPIES_INTERNAL_HPP

/* Internal header - never included outside rabbittus/src/render/, but for
 * tests/rbtrendcopies_tests.cpp.
 *
 * The copies a staged MANY buffer store has in flight (card A62;
 * render/rbtrendbuffers.h, "Writing while the buffer is in use"): the
 * ranges of its staging buffer that submissions not known to have finished
 * copy to the device, each with that submission's serial. A write over one
 * of them is staged apart (card A81, below), since the copy reads those
 * staging bytes until its submission finishes.
 *
 * Appended in serial order at each submission that copies the store's
 * waiting uploads, so the list is sorted by serial and is emptied from the
 * front as the fence passes. The room for an append is reserved by the
 * write that makes the upload, so the submission never allocates for it.
 *
 * And the waiting uploads of a staged MANY store (card A81): ranges of two
 * sources, the store's staging buffer and an upload block a write staged
 * apart has of its own, kept sorted by offset with no two sharing a byte,
 * so the order they are copied in never matters. A write cuts its bytes out
 * of every waiting range first: the latest write of a byte is the one range
 * that names it.
 *
 * Plain arithmetic, with no device in it, so it is tested alone; it
 * includes nothing of Rend or Carrottus GPU for that reason. */

#include "../rbtplaindata.hpp"

#include <eqstd.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

/* Bytes [offset, offset + size) of a store's staging buffer, copied to the
 * device by submission [serial]. */
struct rbtrend_copy_in_flight {
	uint64_t offset;
	uint64_t size;
	uint64_t serial;
};
RBT_PLAIN_DATA(rbtrend_copy_in_flight);

/* The capacity to reserve for [needed] elements where [capacity] are held:
 * [capacity] if enough, else at least twice it. A reserve of exactly what
 * is needed defeats the containers' doubling, so a list whose high-water
 * mark creeps up by one or two (the waiting ranges, the copies in flight)
 * allocated at every new mark, in the steady state of a frame (2026-12-01:
 * a caller's no-allocation test on RADV, 12 a run). */
inline size_t rbtrend_grown_capacity(size_t capacity, size_t needed) {
	if (needed <= capacity)
		return capacity;
	return needed > capacity * 2 ? needed : capacity * 2;
}

/* Room for [more] appends past what [copies] holds, grown geometrically
 * (rbtrend_grown_capacity). False, with nothing changed, if there is no
 * memory for it. */
inline bool rbtrend_copies_reserve(eq::array<rbtrend_copy_in_flight> &copies, size_t more) {
	if (copies.capacity - copies.size() >= more)
		return true;
	return copies.reserve(rbtrend_grown_capacity(copies.capacity, copies.size() + more)) == EQ_SUCCESS;
}

/* Appends a range copied by [serial], at or after every serial the list
 * holds. Never allocates: false, with nothing appended, if no room was
 * reserved for it. */
inline bool rbtrend_copies_append(eq::array<rbtrend_copy_in_flight> &copies, uint64_t offset, uint64_t size, uint64_t serial) {
	if (copies.size() == copies.capacity)
		return false;
	return copies.push({offset, size, serial}) == EQ_SUCCESS;
}

/* Drops every range whose submission has finished: [completed] is the
 * latest serial finished, with every one before it, so those are a run at
 * the front. */
inline void rbtrend_copies_prune(eq::array<rbtrend_copy_in_flight> &copies, uint64_t completed) {
	size_t done = 0;
	while (done < copies.size() && copies[done].serial <= completed)
		++done;
	if (done > 0)
		(void)copies.remove(0, done);
}

/* The index of the first range that shares a byte with [offset, offset +
 * size), or SIZE_MAX. Touching is not overlapping. [size] is not 0; no sum
 * is formed that could wrap. */
inline size_t rbtrend_copies_find_overlap(const eq::array<rbtrend_copy_in_flight> &copies, uint64_t offset, uint64_t size) {
	for (size_t i = 0; i < copies.size(); ++i) {
		const rbtrend_copy_in_flight &copy = copies[i];
		// The range ends at or before the write begins.
		if (copy.offset <= offset && offset - copy.offset >= copy.size)
			continue;
		// The range begins at or after the write ends.
		if (copy.offset > offset && copy.offset - offset >= size)
			continue;
		return i;
	}
	return SIZE_MAX;
}

/* ---- The waiting uploads (card A81) ----
 *
 * [Upload] has `source`, `source_offset`, `offset`, `size` and `owns`. A
 * range read from the staging buffer has `source` the staging buffer and
 * `source_offset` equal to `offset`, and owns nothing. A range staged apart
 * reads its own block; of the pieces a cut leaves of one block, exactly one
 * `owns` it, and that piece's retire is the block's. */

/* Takes bytes [offset, offset + size) out of every range in [uploads]. A
 * range cut in two keeps its block in the left piece; a range taken whole
 * hands its block to another piece of it, or, if none is left, to [drop],
 * which frees it. [size] is not 0. Needs room for one more range than
 * [uploads] holds, reserved by the caller, so it never allocates. */
template <typename Upload, typename Drop>
inline void rbtrend_uploads_cut(std::vector<Upload> &uploads, uint64_t offset, uint64_t size, Drop &&drop) {
	const uint64_t end = offset + size;
	// Ranges ending at or before the cut are left alone.
	size_t i = 0;
	while (i < uploads.size() && uploads[i].offset + uploads[i].size <= offset)
		++i;
	while (i < uploads.size() && uploads[i].offset < end) {
		Upload &range         = uploads[i];
		const uint64_t r_end = range.offset + range.size;
		if (range.offset < offset && r_end > end) {
			// The cut is inside it: two pieces, the right one owning nothing.
			Upload right        = range;
			right.offset        = end;
			right.source_offset = range.source_offset + (end - range.offset);
			right.size          = r_end - end;
			right.owns          = false;
			range.size          = offset - range.offset;
			uploads.insert(uploads.begin() + (std::ptrdiff_t)i + 1, right);
			return;
		}
		if (range.offset < offset) {
			range.size = offset - range.offset;
			++i;
			continue;
		}
		if (r_end > end) {
			// Its tail is past the cut, and every range after it starts past that.
			range.source_offset += end - range.offset;
			range.size   = r_end - end;
			range.offset = end;
			return;
		}
		const Upload gone = range;
		uploads.erase(uploads.begin() + (std::ptrdiff_t)i);
		if (!gone.owns)
			continue;
		bool handed = false;
		for (Upload &other : uploads) {
			if (other.source != gone.source)
				continue;
			other.owns = true;
			handed     = true;
			break;
		}
		if (!handed)
			drop(gone);
	}
}

/* Puts [upload] into [uploads] by its offset, sharing no byte with any
 * range there (rbtrend_uploads_cut() first). A range read from [staging]
 * joins the staging ranges it touches, so there is never more than one for
 * each run of written bytes. Needs room for one more range, reserved by the
 * caller, so it never allocates. */
template <typename Upload, typename Source>
inline void rbtrend_uploads_insert(std::vector<Upload> &uploads, const Upload &upload, Source staging) {
	size_t at = 0;
	while (at < uploads.size() && uploads[at].offset < upload.offset)
		++at;
	if (upload.source != staging) {
		uploads.insert(uploads.begin() + (std::ptrdiff_t)at, upload);
		return;
	}
	const bool left  = at > 0 && uploads[at - 1].source == staging && uploads[at - 1].offset + uploads[at - 1].size == upload.offset;
	const bool right = at < uploads.size() && uploads[at].source == staging && uploads[at].offset == upload.offset + upload.size;
	if (left && right) {
		uploads[at - 1].size += upload.size + uploads[at].size;
		uploads.erase(uploads.begin() + (std::ptrdiff_t)at);
		return;
	}
	if (left) {
		uploads[at - 1].size += upload.size;
		return;
	}
	if (right) {
		uploads[at].offset        = upload.offset;
		uploads[at].source_offset = upload.source_offset;
		uploads[at].size += upload.size;
		return;
	}
	uploads.insert(uploads.begin() + (std::ptrdiff_t)at, upload);
}

/* A write of [upload]'s bytes: cut out of the waiting ranges, then put in.
 * Needs room for two more ranges than [uploads] holds. */
template <typename Upload, typename Source, typename Drop>
inline void rbtrend_uploads_write(std::vector<Upload> &uploads, const Upload &upload, Source staging, Drop &&drop) {
	rbtrend_uploads_cut(uploads, upload.offset, upload.size, drop);
	rbtrend_uploads_insert(uploads, upload, staging);
}

#endif // RBTREND_COPIES_INTERNAL_HPP
