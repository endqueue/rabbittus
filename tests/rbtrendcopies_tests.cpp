// Headless tests for the copies a staged buffer has in flight
// (src/render/rbtrendcopies_internal.hpp; card A62, RBTREND_TODO.md item 61),
// and the waiting uploads of two sources beside them (card A81).
//
// The list is the part of a staged buffer's bookkeeping that is only
// arithmetic: which of its bytes a submission not known to have finished is
// still copying to the device, with that submission's serial. It is an
// internal header, which this one test includes on purpose, as
// rbtrendranges_tests.cpp includes the pools' range list.

#include "rbtrendcopies_internal.hpp"
#include <stdint.h>
#include <stdio.h>
#include <vector>

static int failures = 0;
static const char *current_test = "";

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            printf("FAIL %s (%s:%d): %s\n", current_test, __FILE__, __LINE__, #condition);                           \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

// ---- Helpers ------------------------------------------------------------------

// The same sequence on every platform and every run.
static uint32_t random_state = 0x2545F491u;
static uint32_t next_random()
{
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return random_state;
}

// The slow obvious answer: every range, kept or not, looked at one by one.
static size_t reference_overlap(const std::vector<rbtrend_copy_in_flight> &ranges, uint64_t completed, uint64_t offset,
                                uint64_t size)
{
    for (size_t i = 0; i < ranges.size(); i++)
    {
        if (ranges[i].serial <= completed)
            continue;
        const bool before = ranges[i].offset + ranges[i].size <= offset;
        const bool after = ranges[i].offset >= offset + size;
        if (!before && !after)
            return i;
    }
    return SIZE_MAX;
}

// ---- Tests --------------------------------------------------------------------

static void test_empty_list()
{
    current_test = "empty list";
    eq::array<rbtrend_copy_in_flight> copies;
    CHECK(rbtrend_copies_find_overlap(copies, 0, 1) == SIZE_MAX);
    rbtrend_copies_prune(copies, 0);
    rbtrend_copies_prune(copies, UINT64_MAX);
    CHECK(copies.empty());
    // No room reserved: the append refuses rather than allocate.
    CHECK(!rbtrend_copies_append(copies, 0, 16, 1));
    CHECK(copies.empty());
}

static void test_append_and_prune()
{
    current_test = "append and prune";
    eq::array<rbtrend_copy_in_flight> copies;
    CHECK(rbtrend_copies_reserve(copies, 4));
    CHECK(rbtrend_copies_append(copies, 0, 16, 3));
    CHECK(rbtrend_copies_append(copies, 64, 16, 3));
    CHECK(rbtrend_copies_append(copies, 32, 8, 5));
    CHECK(rbtrend_copies_append(copies, 128, 8, 6));
    CHECK(copies.size() == 4);
    // Room for four, all taken: a fifth is refused, nothing changed.
    CHECK(!rbtrend_copies_append(copies, 256, 8, 7));
    CHECK(copies.size() == 4);

    // Nothing finished: nothing goes.
    rbtrend_copies_prune(copies, 2);
    CHECK(copies.size() == 4);
    // Serial 3 finished: both of its ranges go, from the front.
    rbtrend_copies_prune(copies, 3);
    CHECK(copies.size() == 2);
    CHECK(copies[0].offset == 32 && copies[0].serial == 5);
    // Past 5 but short of 6.
    rbtrend_copies_prune(copies, 5);
    CHECK(copies.size() == 1);
    CHECK(copies[0].offset == 128);
    rbtrend_copies_prune(copies, 6);
    CHECK(copies.empty());
}

static void test_overlap_and_touch()
{
    current_test = "overlap and touch";
    eq::array<rbtrend_copy_in_flight> copies;
    CHECK(rbtrend_copies_reserve(copies, 2));
    CHECK(rbtrend_copies_append(copies, 100, 50, 1)); // bytes 100 to 149
    CHECK(rbtrend_copies_append(copies, 300, 10, 2)); // bytes 300 to 309

    // Touching is not overlapping.
    CHECK(rbtrend_copies_find_overlap(copies, 0, 100) == SIZE_MAX);
    CHECK(rbtrend_copies_find_overlap(copies, 150, 150) == SIZE_MAX);
    CHECK(rbtrend_copies_find_overlap(copies, 310, 1) == SIZE_MAX);
    // One byte in, at either end.
    CHECK(rbtrend_copies_find_overlap(copies, 0, 101) == 0);
    CHECK(rbtrend_copies_find_overlap(copies, 149, 1) == 0);
    CHECK(rbtrend_copies_find_overlap(copies, 309, 4) == 1);
    // Inside, and around.
    CHECK(rbtrend_copies_find_overlap(copies, 120, 2) == 0);
    CHECK(rbtrend_copies_find_overlap(copies, 50, 1000) == 0);
    CHECK(rbtrend_copies_find_overlap(copies, 200, 1000) == 1);
    // At the very top of the address range, no sum wraps.
    CHECK(rbtrend_copies_find_overlap(copies, UINT64_MAX - 4, 4) == SIZE_MAX);
}

static void test_reserve_keeps_append_allocation_free()
{
    current_test = "reserve keeps the append allocation-free";
    eq::array<rbtrend_copy_in_flight> copies;
    CHECK(rbtrend_copies_reserve(copies, 8));
    const rbtrend_copy_in_flight *data = copies.data;
    const size_t capacity = copies.capacity;
    CHECK(capacity >= 8);
    // A steady state: four in, the oldest out, again and again. The storage
    // never moves and never grows.
    uint64_t serial = 1;
    for (int round = 0; round < 100; round++)
    {
        for (int i = 0; i < 4; i++)
            CHECK(rbtrend_copies_append(copies, (uint64_t)i * 64, 32, serial));
        if (serial > 1)
            rbtrend_copies_prune(copies, serial - 1);
        CHECK(copies.size() <= 8);
        serial++;
        // A reserve that already has its room changes nothing.
        CHECK(rbtrend_copies_reserve(copies, 4));
    }
    CHECK(copies.data == data);
    CHECK(copies.capacity == capacity);
}

static void test_against_brute_force()
{
    current_test = "against brute force";
    eq::array<rbtrend_copy_in_flight> copies;
    std::vector<rbtrend_copy_in_flight> all;
    uint64_t serial = 1;
    uint64_t completed = 0;
    for (uint32_t step = 0; step < 20000; step++)
    {
        const uint32_t what = next_random() % 8;
        if (what < 3)
        {
            // A submission copying up to three ranges.
            const uint32_t count = 1 + next_random() % 3;
            CHECK(rbtrend_copies_reserve(copies, count));
            serial++;
            for (uint32_t i = 0; i < count; i++)
            {
                const uint64_t offset = next_random() % 4096;
                const uint64_t size = 1 + next_random() % 256;
                CHECK(rbtrend_copies_append(copies, offset, size, serial));
                all.push_back({offset, size, serial});
            }
        }
        else if (what < 5)
        {
            // The GPU moves on, never past the last serial taken.
            if (completed < serial)
                completed += 1 + next_random() % (uint32_t)(serial - completed);
            rbtrend_copies_prune(copies, completed);
        }
        else
        {
            const uint64_t offset = next_random() % 4400;
            const uint64_t size = 1 + next_random() % 300;
            const size_t expected = reference_overlap(all, completed, offset, size);
            rbtrend_copies_prune(copies, completed);
            const size_t found = rbtrend_copies_find_overlap(copies, offset, size);
            if ((expected == SIZE_MAX) != (found == SIZE_MAX))
            {
                printf("FAIL %s: the list and the reference disagree at step %u\n", current_test, step);
                failures++;
                return;
            }
            // The first overlapping range kept is the reference's first
            // overlapping range not finished.
            if (found != SIZE_MAX)
            {
                const rbtrend_copy_in_flight &mine = copies[found];
                const rbtrend_copy_in_flight &theirs = all[expected];
                CHECK(mine.offset == theirs.offset && mine.size == theirs.size && mine.serial == theirs.serial);
            }
        }
        // What is kept is in serial order, and every kept serial unfinished.
        for (size_t i = 0; i < copies.size(); i++)
        {
            if (i > 0)
                CHECK(copies[i - 1].serial <= copies[i].serial);
        }
    }
}


// ---- The waiting uploads (card A81) ------------------------------------------

// A range as the store holds one: source 0 is the staging buffer, any other
// a block staged apart.
struct test_upload
{
    int source;
    uint64_t source_offset;
    uint64_t offset;
    uint64_t size;
    bool owns;
};

static const int staging_source = 0;

// A store of [bytes] bytes, its writes and the slow obvious answer beside
// them: what the device should hold after the waiting ranges are copied is
// every byte's latest write, whatever source carried it.
struct upload_model
{
    std::vector<uint8_t> device;
    std::vector<uint8_t> staging;
    std::vector<std::vector<uint8_t>> blocks; // [0] unused: the staging buffer's id
    std::vector<bool> block_live;
    std::vector<uint8_t> expected;
    std::vector<test_upload> uploads;
    size_t dropped = 0;

    explicit upload_model(size_t bytes) : device(bytes, 0), staging(bytes, 0), blocks(1), block_live(1, false), expected(bytes, 0) {}

    void write(uint64_t offset, uint64_t size, uint8_t value, bool apart)
    {
        uploads.reserve(uploads.size() + 2);
        const size_t before = uploads.size();
        const size_t capacity = uploads.capacity();
        test_upload upload{};
        upload.offset = offset;
        upload.size = size;
        if (apart)
        {
            blocks.push_back(std::vector<uint8_t>(size, value));
            block_live.push_back(true);
            upload.source = (int)blocks.size() - 1;
            upload.source_offset = 0;
            upload.owns = true;
        }
        else
        {
            for (uint64_t i = 0; i < size; i++)
                staging[offset + i] = value;
            upload.source = staging_source;
            upload.source_offset = offset;
            upload.owns = false;
        }
        for (uint64_t i = 0; i < size; i++)
            expected[offset + i] = value;
        rbtrend_uploads_write(uploads, upload, staging_source, [this](const test_upload &gone) {
            CHECK(gone.source != staging_source);
            CHECK(block_live[gone.source]);
            block_live[gone.source] = false;
            dropped++;
        });
        // At most two more, and never past the room reserved.
        CHECK(uploads.size() <= before + 2);
        CHECK(uploads.capacity() == capacity);
        check_shape();
    }

    // Sorted, no two sharing a byte, staging ranges at their own offset and
    // never touching each other, and each live block owned by one piece.
    void check_shape()
    {
        for (size_t i = 0; i < uploads.size(); i++)
        {
            const test_upload &u = uploads[i];
            CHECK(u.size > 0);
            if (i > 0)
            {
                const test_upload &p = uploads[i - 1];
                CHECK(p.offset + p.size <= u.offset);
                if (p.source == staging_source && u.source == staging_source)
                    CHECK(p.offset + p.size < u.offset);
            }
            if (u.source == staging_source)
            {
                CHECK(u.source_offset == u.offset);
                CHECK(!u.owns);
            }
            else
            {
                CHECK(block_live[u.source]);
                CHECK(u.source_offset + u.size <= blocks[u.source].size());
            }
        }
        for (size_t b = 1; b < blocks.size(); b++)
        {
            if (!block_live[b])
                continue;
            size_t pieces = 0;
            size_t owners = 0;
            for (const test_upload &u : uploads)
            {
                if (u.source != (int)b)
                    continue;
                pieces++;
                if (u.owns)
                    owners++;
            }
            CHECK(pieces > 0);
            CHECK(owners == 1);
        }
    }

    // The submission: every range copied, in reverse order to show the
    // order doesn't matter, and every block retired by its owner.
    bool submit()
    {
        for (size_t i = uploads.size(); i-- > 0;)
        {
            const test_upload &u = uploads[i];
            const std::vector<uint8_t> &from = u.source == staging_source ? staging : blocks[u.source];
            for (uint64_t k = 0; k < u.size; k++)
                device[u.offset + k] = from[u.source_offset + k];
            if (u.owns)
                block_live[u.source] = false;
        }
        uploads.clear();
        for (size_t b = 1; b < block_live.size(); b++)
            CHECK(!block_live[b]);
        return device == expected;
    }
};

static void test_uploads_apart_after_staging()
{
    current_test = "uploads: staged apart over staging ranges";
    upload_model model(64);
    model.write(8, 16, 1, false);  // staging 8 to 23
    model.write(30, 10, 2, false); // staging 30 to 39
    // Apart over the end of the first, the gap and the start of the second.
    model.write(20, 12, 3, true);
    CHECK(model.uploads.size() == 3);
    CHECK(model.uploads[0].offset == 8 && model.uploads[0].size == 12);
    CHECK(model.uploads[1].source == 1 && model.uploads[1].offset == 20 && model.uploads[1].size == 12);
    CHECK(model.uploads[2].offset == 32 && model.uploads[2].size == 8);
    // Apart inside a staging range: cut in two.
    model.write(10, 2, 4, true);
    CHECK(model.uploads.size() == 5);
    CHECK(model.submit());
}

static void test_uploads_staging_after_apart()
{
    current_test = "uploads: staging ranges over one staged apart";
    upload_model model(64);
    model.write(16, 32, 1, true); // block 1, bytes 16 to 47
    // Staging inside it: the block in two pieces, the left one owning it.
    model.write(24, 8, 2, false);
    CHECK(model.uploads.size() == 3);
    CHECK(model.uploads[0].source == 1 && model.uploads[0].owns);
    CHECK(model.uploads[2].source == 1 && !model.uploads[2].owns && model.uploads[2].source_offset == 16);
    // The owning piece covered whole: the other piece owns the block now.
    model.write(12, 14, 3, false);
    CHECK(model.uploads.size() == 2);
    CHECK(model.uploads[0].source == staging_source && model.uploads[0].offset == 12 && model.uploads[0].size == 20);
    CHECK(model.uploads[1].source == 1 && model.uploads[1].owns);
    CHECK(model.dropped == 0);
    // And that covered too: the block is freed at once.
    model.write(30, 20, 4, false);
    CHECK(model.uploads.size() == 1);
    CHECK(model.dropped == 1);
    CHECK(model.submit());
}

static void test_uploads_against_model()
{
    current_test = "uploads against a byte model";
    random_state = 0x9E3779B9u;
    upload_model model(1024);
    for (unsigned step = 0; step < 20000; step++)
    {
        if (next_random() % 12 == 0)
        {
            if (!model.submit())
            {
                printf("FAIL %s: the device differs from the writes at step %u\n", current_test, step);
                failures++;
                return;
            }
            continue;
        }
        const uint64_t offset = next_random() % 1000;
        const uint64_t size = 1 + next_random() % (1024 - offset < 200 ? 1024 - offset : 200);
        const bool apart = next_random() % 3 == 0;
        model.write(offset, size, (uint8_t)(1 + next_random() % 255), apart);
    }
    CHECK(model.submit());
}

int main()
{
    test_empty_list();
    test_append_and_prune();
    test_overlap_and_touch();
    test_reserve_keeps_append_allocation_free();
    test_against_brute_force();
    test_uploads_apart_after_staging();
    test_uploads_staging_after_apart();
    test_uploads_against_model();

    if (failures)
    {
        printf("%d check(s) failed\n", failures);
        return 1;
    }
    printf("all copies-in-flight tests passed\n");
    return 0;
}
