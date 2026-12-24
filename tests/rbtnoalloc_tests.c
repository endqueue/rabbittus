// No allocation per frame (ROADMAP.md, section 3.1, "Data-oriented
// checks"): each module's steady state, after a warm-up, counted for 100
// frames with every heap allocation the measuring thread makes, through
// tests/alloctrace.h, which says what each platform's hook sees and how
// each allocation is put down to the code that asked for it: only ours
// (this executable's) must be none. Where no hook is available the test
// says so and passes nothing off as checked.
//
// A frame, per module: Rabbittus Audio's render (the audio callback) and update
// with sounds playing and the limiter on; Rabbittus Math's ray casts against a
// mesh's BVH; Rabbittus Math's noise, every call and kind over 10,000
// places, alone and split on a pool; Rabbittus Math's elementary functions,
// each over 10,000 elements; Rabbittus Math's fog, each call over 4,096
// points, and a noise volume's slice baked and read; Rabbittus Jobs' reference pool running a task; Rabbittus Text laying the
// same label out again with a layout it keeps, and taking a glyph's outline
// again. Rend's frame needs a GPU:
// ../rabbittustests measures it.
//
// Written in C, as the other tests of C headers are. Takes Rabbittus Text's data
// folder as its argument, and Rabbittus Audio's as its second.

#include "audio/rbtaudio.h"
#include "jobs/rbtjobs.h"
#include "math/rbtmathbvh.h"
#include "math/rbtmathclouds.h"
#include "math/rbtmathfog.h"
#include "math/rbtmathfunctions.h"
#include "math/rbtmathnoise.h"
#include "math/rbtmathsolar.h"
#include "text/rbttext.h"
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;
#define CHECK(condition)                                                                                              \
    do                                                                                                                \
    {                                                                                                                 \
        if (!(condition))                                                                                             \
        {                                                                                                             \
            printf("FAIL (%s:%d): %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                               \
        }                                                                                                             \
    } while (0)

// ---- Counting ----------------------------------------------------------------

#include "alloctrace.h"

static void start_counting(void)
{
    alloc_trace_start();
}
static void stop_counting(void)
{
    alloc_trace_stop();
}

#define FRAMES 100

// The hook counts at all: one malloc and one calloc of the measuring thread,
// counted as two of ours. A zero everywhere else means nothing if this is
// zero too.
static void test_hook_counts(void)
{
    start_counting();
    void *volatile a = malloc(24);
    void *volatile b = calloc(3, 8);
    stop_counting();
    free(a);
    free(b);
    printf("rbtnoalloc_tests: the hook counted %lu of 2 known allocations of ours\n", alloc_trace_ours());
    CHECK(alloc_trace_ours() == 2);
}

// Ours must be none; what other modules asked for is reported, not
// counted.
static void report(const char *what)
{
    char line[256];
    snprintf(line, sizeof(line), "rbtnoalloc_tests: %s, %d frames", what, FRAMES);
    alloc_trace_report(line, 4);
    if (alloc_trace_ours() != 0)
        failures++;
}

// ---- Rabbittus Audio ---------------------------------------------------------------------

static const CRAUDIO_CHANNEL_POSITION stereo[2] = {CRAUDIO_CHANNEL_POSITION_FL, CRAUDIO_CHANNEL_POSITION_FR};
static float tone[4800];
static float out[2 * 512];

static void test_audio(void)
{
    RBTAUDIO_MIXER_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_AUDIO_MIXER_DESC;
    desc.format.sample_format = CRAUDIO_SAMPLE_FORMAT_F32;
    desc.format.sample_rate = 48000;
    desc.format.channel_count = 2;
    desc.format.interleaved = true;
    desc.format.positions = stereo;
    desc.max_frames = 512;
    desc.max_voices = 64;
    desc.max_real_voices = 16;
    desc.max_fading_voices = 4;
    desc.transition_fade_us = 10000;
    desc.max_sounds = 8;
    desc.max_concurrency_groups = 4;
    desc.max_buses = 4;
    desc.max_modifiers = 4;
    desc.queue_capacity = 64;
    desc.resampler = RBTAUDIO_RESAMPLER_LINEAR;
    desc.limiter = RBTAUDIO_LIMITER_ON;
    desc.limiter_lookahead_us = 1500;
    desc.limiter_release_us = 80000;
    desc.limiter_ceiling = 0.97f;
    desc.gain = 1.0f;
    rbtaudio_mixer mixer = NULL;
    CHECK(rbtaudio_mixer_create(&desc, &mixer, NULL) == RBT_RESULT_OK);
    if (!mixer)
        return;
    for (size_t i = 0; i < sizeof(tone) / sizeof(tone[0]); i++)
        tone[i] = (float)((i % 96) < 48 ? 0.5 : -0.5);
    RBTAUDIO_SOUND_DESC sd;
    memset(&sd, 0, sizeof(sd));
    sd.base.type = RBT_STRUCT_TYPE_AUDIO_SOUND_DESC;
    sd.samples = tone;
    sd.frame_count = sizeof(tone) / sizeof(tone[0]);
    sd.channel_count = 1;
    sd.sample_rate = 44100; // resampled
    sd.virtual_behavior = RBTAUDIO_VIRTUAL_KILL;
    RBTAUDIO_SOUND sound = 0;
    CHECK(rbtaudio_sound_create(mixer, &sd, &sound, NULL) == RBT_RESULT_OK);
    RBTAUDIO_PLAY_DESC play;
    memset(&play, 0, sizeof(play));
    play.base.type = RBT_STRUCT_TYPE_AUDIO_PLAY_DESC;
    play.gain = 1.0f;
    play.rate = 1.0f;
    play.placement = RBTAUDIO_PLACEMENT_ANGLES;
    play.virtual_behavior = RBTAUDIO_VIRTUAL_KILL;
    play.priority = 128;
    play.loop = true;
    for (int i = 0; i < 3; i++)
    {
        RBTAUDIO_VOICE voice = 0;
        CHECK(rbtaudio_play(mixer, sound, &play, &voice) == RBT_RESULT_OK);
    }
    // The warm-up: the queue drained, the voices started.
    for (int f = 0; f < 4; f++)
    {
        CHECK(rbtaudio_mixer_update(mixer, NULL) == RBT_RESULT_OK);
        rbtaudio_mixer_render(mixer, out, 512, NULL);
    }
    start_counting();
    for (int f = 0; f < FRAMES; f++)
    {
        CHECK(rbtaudio_mixer_update(mixer, NULL) == RBT_RESULT_OK);
        rbtaudio_mixer_render(mixer, out, 512, NULL);
    }
    stop_counting();
    report("Rabbittus Audio's update and render, three looping voices resampled, the limiter on");
    rbtaudio_mixer_destroy(mixer);
}

// Rabbittus Audio's streamed voices (RBTAUDIO_TODO.md item 15): a voice of a
// streamed sound playing, looped, past its prefetch, update, render and
// collect; with no scheduler, so the decoding runs inside the update on this
// thread, and on a pool of four (this thread counted as it waits). The
// stream's start - its one allocation, its decoder's open and first fill -
// is counted apart and reported, not checked. Pending while the mixer
// refuses streams (RBT_RESULT_NOT_IMPLEMENTED).

static bool read_file(const char *dir, const char *name, unsigned char **out, uint64_t *out_size)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s", dir ? dir : ".", name);
    FILE *file = fopen(path, "rb");
    CHECK(file != NULL);
    if (!file)
        return false;
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    *out = (unsigned char *)malloc(size > 0 ? (size_t)size : 1);
    bool read = *out && size > 0 && fread(*out, 1, (size_t)size, file) == (size_t)size;
    fclose(file);
    CHECK(read);
    *out_size = (uint64_t)size;
    return read;
}

typedef struct memory_bytes
{
    const unsigned char *bytes;
    uint64_t size;
} memory_bytes;

static bool memory_read(void *user, uint64_t offset, void *buffer, uint64_t count)
{
    const memory_bytes *memory = (const memory_bytes *)user;
    if (offset > memory->size || count > memory->size - offset)
        return false;
    memcpy(buffer, memory->bytes + offset, (size_t)count);
    return true;
}

static void stream_scenario(const char *dir, const char *name, RBTAUDIO_STREAM_CODEC codec, const char *codec_name,
                            const RBTJOBS_SCHEDULER *scheduler)
{
    unsigned char *bytes = NULL;
    uint64_t size = 0;
    if (!read_file(dir, name, &bytes, &size))
    {
        free(bytes);
        return;
    }
    memory_bytes memory = {bytes, size};
    RBTAUDIO_MIXER_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_AUDIO_MIXER_DESC;
    desc.format.sample_format = CRAUDIO_SAMPLE_FORMAT_F32;
    desc.format.sample_rate = 48000;
    desc.format.channel_count = 2;
    desc.format.interleaved = true;
    desc.format.positions = stereo;
    desc.max_frames = 512;
    desc.max_voices = 16;
    desc.max_real_voices = 4;
    desc.max_fading_voices = 2;
    desc.transition_fade_us = 10000;
    desc.max_sounds = 4;
    desc.queue_capacity = 16;
    desc.resampler = RBTAUDIO_RESAMPLER_SINC;
    desc.limiter = RBTAUDIO_LIMITER_OFF;
    desc.gain = 1.0f;
    desc.max_streams = 2;
    desc.scheduler = scheduler;
    rbtaudio_mixer mixer = NULL;
    RBT_RESULT result = rbtaudio_mixer_create(&desc, &mixer, NULL);
    if (result == RBT_RESULT_NOT_IMPLEMENTED)
    {
        printf("rbtnoalloc_tests: Rabbittus Audio's streamed %s voice: pending (not implemented yet)\n", codec_name);
        free(bytes);
        return;
    }
    CHECK(result == RBT_RESULT_OK);
    RBTAUDIO_SOUND_DESC sd;
    memset(&sd, 0, sizeof(sd));
    sd.base.type = RBT_STRUCT_TYPE_AUDIO_SOUND_DESC;
    sd.virtual_behavior = RBTAUDIO_VIRTUAL_CONTINUE;
    sd.stream_codec = codec;
    sd.stream_source.user = &memory;
    sd.stream_source.size = size;
    sd.stream_source.read = memory_read;
    sd.stream_ring_us = 100000;
    RBTAUDIO_SOUND sound = 0;
    CHECK(mixer && rbtaudio_sound_create(mixer, &sd, &sound, NULL) == RBT_RESULT_OK);
    if (sound)
    {
        RBTAUDIO_PLAY_DESC play;
        memset(&play, 0, sizeof(play));
        play.base.type = RBT_STRUCT_TYPE_AUDIO_PLAY_DESC;
        play.gain = 1.0f;
        play.rate = 1.0f;
        play.placement = RBTAUDIO_PLACEMENT_ANGLES;
        play.priority = 128;
        play.loop = true;
        RBTAUDIO_VOICE voice = 0;
        CHECK(rbtaudio_play(mixer, sound, &play, &voice) == RBT_RESULT_OK);
        // The start, apart: the first render (the prefetch), and the update
        // that opens the stream and fills its ring.
        start_counting();
        rbtaudio_mixer_render(mixer, out, 512, NULL);
        CHECK(rbtaudio_mixer_update(mixer, NULL) == RBT_RESULT_OK);
        stop_counting();
        printf("rbtnoalloc_tests: Rabbittus Audio's streamed %s voice's start%s: %lu allocation(s) of ours (the stream's "
               "block%s), not checked\n",
               codec_name, scheduler ? " on a pool" : "", alloc_trace_ours(),
               codec == RBTAUDIO_STREAM_CODEC_OPUS ? ", and opusfile's and libopus's own" : "");
        // The warm-up: past the prefetch, the ring wrapping.
        for (int f = 0; f < 8; f++)
        {
            rbtaudio_mixer_render(mixer, out, 512, NULL);
            CHECK(rbtaudio_mixer_update(mixer, NULL) == RBT_RESULT_OK);
            rbtaudio_mixer_collect(mixer);
        }
        start_counting();
        for (int f = 0; f < FRAMES; f++)
        {
            rbtaudio_mixer_render(mixer, out, 512, NULL);
            CHECK(rbtaudio_mixer_update(mixer, NULL) == RBT_RESULT_OK);
            rbtaudio_mixer_collect(mixer);
        }
        stop_counting();
        char what[160];
        snprintf(what, sizeof(what), "Rabbittus Audio's streamed %s voice, update, render and collect%s", codec_name,
                 scheduler ? ", decoding on a pool of four" : ", decoding in the update");
        report(what);
        CHECK(rbtaudio_sound_get_underrun_frames(mixer, sound) == 0);
    }
    rbtaudio_mixer_destroy(mixer);
    free(bytes);
}

static void test_audio_streams(const char *dir)
{
    static const char *const names[3] = {"stream.flac", "stream.ogg", "stream.opus"};
    static const RBTAUDIO_STREAM_CODEC codecs[3] = {RBTAUDIO_STREAM_CODEC_FLAC, RBTAUDIO_STREAM_CODEC_VORBIS,
                                                   RBTAUDIO_STREAM_CODEC_OPUS};
    static const char *const codec_names[3] = {"FLAC", "Ogg Vorbis", "Ogg Opus"};
    RBTJOBS_POOL_DESC pd;
    memset(&pd, 0, sizeof(pd));
    pd.base.type = RBT_STRUCT_TYPE_JOBS_POOL_DESC;
    pd.thread_count = 3;
    pd.max_tasks = 4;
    rbtjobs_pool pool = NULL;
    CHECK(rbtjobs_pool_create(&pd, &pool, NULL) == RBT_RESULT_OK);
    RBTJOBS_SCHEDULER scheduler;
    memset(&scheduler, 0, sizeof(scheduler));
    scheduler.base.type = RBT_STRUCT_TYPE_JOBS_SCHEDULER;
    if (pool)
        CHECK(rbtjobs_pool_get_scheduler(pool, &scheduler) == RBT_RESULT_OK);
    for (int c = 0; c < 3; c++)
    {
        stream_scenario(dir, names[c], codecs[c], codec_names[c], NULL);
        if (pool)
            stream_scenario(dir, names[c], codecs[c], codec_names[c], &scheduler);
    }
    rbtjobs_pool_destroy(pool);
}

// ---- Rabbittus Math ----------------------------------------------------------------------

// Rabbittus Audio's spatial audio (RBTAUDIO_TODO.md item 16): 256 world-placed
// voices, every one moved each frame (rbtaudio_mixer_set_emitters()), two
// listeners set each frame, then the update and the render; with no
// scheduler, and on a pool of four (the mixer's scheduler, read only for
// streams, so nothing differs but that it is given one).

static void spatial_scenario(const RBTJOBS_SCHEDULER *scheduler)
{
    enum
    {
        VOICES = 256
    };
    RBTAUDIO_SPATIAL_DESC spatial;
    memset(&spatial, 0, sizeof(spatial));
    spatial.base.type = RBT_STRUCT_TYPE_AUDIO_SPATIAL_DESC;
    spatial.handedness = RBTAUDIO_HANDEDNESS_RIGHT;
    spatial.max_listeners = 2;
    spatial.max_attenuations = 2;
    spatial.speed_of_sound = 343.0f;
    RBTAUDIO_MIXER_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_AUDIO_MIXER_DESC;
    desc.base.next = &spatial.base;
    desc.format.sample_format = CRAUDIO_SAMPLE_FORMAT_F32;
    desc.format.sample_rate = 48000;
    desc.format.channel_count = 2;
    desc.format.interleaved = true;
    desc.format.positions = stereo;
    desc.max_frames = 512;
    desc.max_voices = VOICES;
    desc.max_real_voices = 64;
    desc.max_fading_voices = 8;
    desc.transition_fade_us = 10000;
    desc.max_sounds = 2;
    desc.max_streams = scheduler ? 1 : 0;
    desc.scheduler = scheduler;
    desc.queue_capacity = VOICES;
    desc.resampler = RBTAUDIO_RESAMPLER_LINEAR;
    desc.limiter = RBTAUDIO_LIMITER_OFF;
    desc.virtual_threshold = 0.001f;
    desc.gain = 1.0f;
    rbtaudio_mixer mixer = NULL;
    CHECK(rbtaudio_mixer_create(&desc, &mixer, NULL) == RBT_RESULT_OK);
    if (!mixer)
        return;
    RBTAUDIO_SOUND_DESC sd;
    memset(&sd, 0, sizeof(sd));
    sd.base.type = RBT_STRUCT_TYPE_AUDIO_SOUND_DESC;
    sd.samples = tone;
    sd.frame_count = sizeof(tone) / sizeof(tone[0]);
    sd.channel_count = 1;
    sd.sample_rate = 48000;
    sd.virtual_behavior = RBTAUDIO_VIRTUAL_CONTINUE;
    RBTAUDIO_SOUND sound = 0;
    CHECK(rbtaudio_sound_create(mixer, &sd, &sound, NULL) == RBT_RESULT_OK);
    RBTAUDIO_ATTENUATION_DESC ad;
    memset(&ad, 0, sizeof(ad));
    ad.base.type = RBT_STRUCT_TYPE_AUDIO_ATTENUATION_DESC;
    ad.rolloff = RBTAUDIO_ROLLOFF_INVERSE;
    ad.min_distance = 1.0f;
    ad.max_distance = 50.0f;
    ad.rolloff_factor = 1.0f;
    ad.cone_inner_angle = 2.0f;
    ad.cone_outer_angle = 4.0f;
    ad.cone_outer_gain = 0.3f;
    ad.doppler_factor = 1.0f;
    ad.priority_offset = -50;
    RBTAUDIO_ATTENUATION attenuation = 0;
    CHECK(rbtaudio_attenuation_create(mixer, &ad, &attenuation, NULL) == RBT_RESULT_OK);
    static RBTAUDIO_VOICE voices[VOICES];
    static RBTAUDIO_EMITTER places[VOICES];
    for (int v = 0; v < VOICES; v++)
    {
        memset(&places[v], 0, sizeof(places[v]));
        places[v].position.x = 2.0 * cos(v);
        places[v].position.z = 2.0 + v * 0.2;
        places[v].forward.x = 1.0f;
        RBTAUDIO_PLAY_DESC play;
        memset(&play, 0, sizeof(play));
        play.base.type = RBT_STRUCT_TYPE_AUDIO_PLAY_DESC;
        play.gain = 0.1f;
        play.rate = 1.0f;
        play.priority = (uint8_t)(v % 200);
        play.loop = true;
        play.placement = RBTAUDIO_PLACEMENT_WORLD;
        play.emitter = &places[v];
        play.attenuation = attenuation;
        CHECK(rbtaudio_play(mixer, sound, &play, &voices[v]) == RBT_RESULT_OK);
    }
    RBTAUDIO_LISTENER listeners[2];
    memset(listeners, 0, sizeof(listeners));
    listeners[0].forward.z = -1.0f;
    listeners[0].up.y = 1.0f;
    listeners[1] = listeners[0];
    listeners[1].position.x = 40.0;
    for (int f = 0; f < FRAMES + 4; f++)
    {
        if (f == 4)
            start_counting();
        for (int v = 0; v < VOICES; v++)
        {
            places[v].position.x += 0.01;
            places[v].velocity.x = 0.6f;
        }
        listeners[0].position.z = 0.05 * f;
        CHECK(rbtaudio_mixer_set_listeners(mixer, listeners, 2, NULL) == RBT_RESULT_OK);
        CHECK(rbtaudio_mixer_set_emitters(mixer, voices, places, VOICES, NULL) == RBT_RESULT_OK);
        CHECK(rbtaudio_mixer_update(mixer, NULL) == RBT_RESULT_OK);
        rbtaudio_mixer_render(mixer, out, 512, NULL);
    }
    stop_counting();
    report(scheduler ? "Rabbittus Audio's spatial audio, 256 moving voices, two listeners, a pool of four"
                     : "Rabbittus Audio's spatial audio, 256 moving voices, two listeners");
    rbtaudio_mixer_destroy(mixer);
}

static void test_audio_spatial(void)
{
    spatial_scenario(NULL);
    RBTJOBS_POOL_DESC pd;
    memset(&pd, 0, sizeof(pd));
    pd.base.type = RBT_STRUCT_TYPE_JOBS_POOL_DESC;
    pd.thread_count = 3;
    pd.max_tasks = 4;
    pd.debug_name = "rbtnoalloc_tests spatial";
    rbtjobs_pool pool = NULL;
    CHECK(rbtjobs_pool_create(&pd, &pool, NULL) == RBT_RESULT_OK);
    if (pool)
    {
        RBTJOBS_SCHEDULER scheduler;
        memset(&scheduler, 0, sizeof(scheduler));
        scheduler.base.type = RBT_STRUCT_TYPE_JOBS_SCHEDULER;
        CHECK(rbtjobs_pool_get_scheduler(pool, &scheduler) == RBT_RESULT_OK);
        spatial_scenario(&scheduler);
    }
    rbtjobs_pool_destroy(pool);
}

static void test_bvh(void)
{
    // A grid of 32 x 32 quads, two triangles each.
    enum { N = 32 };
    static RbtDVec3 positions[(N + 1) * (N + 1)];
    static uint32_t indices[N * N * 6];
    for (int y = 0; y <= N; y++)
        for (int x = 0; x <= N; x++)
        {
            RbtDVec3 p = {(double)x, (double)y, (double)((x * 7 + y * 3) % 5) * 0.1};
            positions[y * (N + 1) + x] = p;
        }
    uint32_t k = 0;
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++)
        {
            const uint32_t a = (uint32_t)(y * (N + 1) + x), b = a + 1, c = a + N + 1, d = c + 1;
            const uint32_t quad[6] = {a, b, c, b, d, c};
            memcpy(indices + k, quad, sizeof(quad));
            k += 6;
        }
    RBTMATH_MESH_BVH_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_MATH_MESH_BVH_DESC;
    desc.positions = positions;
    desc.position_count = (N + 1) * (N + 1);
    desc.indices = indices;
    desc.index_count = k;
    rbtmath_mesh_bvh bvh = NULL;
    CHECK(rbtmath_mesh_bvh_create(&desc, &bvh) == RBT_RESULT_OK);
    if (!bvh)
        return;
    unsigned long hits = 0;
    start_counting();
    for (int f = 0; f < FRAMES; f++)
        for (int r = 0; r < 64; r++)
        {
            RBTMATH_RAY ray;
            memset(&ray, 0, sizeof(ray));
            ray.origin.x = 0.5 + (double)((f * 13 + r * 7) % N);
            ray.origin.y = 0.5 + (double)((f * 5 + r * 11) % N);
            ray.origin.z = 10.0;
            ray.direction.z = -1.0;
            ray.t_min = 0.0;
            ray.t_max = 100.0;
            RBTMATH_MESH_HIT hit;
            hits += rbtmath_mesh_bvh_cast(bvh, &ray, &hit);
        }
    stop_counting();
    CHECK(hits == FRAMES * 64);
    report("Rabbittus Math's ray casts, 64 a frame");

    // Volume tests over the same grid: a box over part of it, its bounds,
    // then both mesh tests, placed by a transform, with a clip plane.
    RBTMATH_PLANE planes[6] = {
        {{1, 0, 0}, -2.0}, {{-1, 0, 0}, 9.0}, {{0, 1, 0}, -2.0}, {{0, -1, 0}, 9.0}, {{0, 0, 1}, 5.0}, {{0, 0, -1}, 5.0},
    };
    RBTMATH_PLANE clip = {{0, 0, -1}, 0.3};
    RBTMATH_VOLUME volume;
    volume.planes = planes;
    volume.plane_count = 6;
    volume.clip_planes = &clip;
    volume.clip_plane_count = 1;
    RbtDMat4 move;
    memset(&move, 0, sizeof(move));
    move.m[0] = move.m[5] = move.m[10] = move.m[15] = 1.0;
    RBTMATH_AABB bounds = rbtmath_mesh_bvh_get_bounds(bvh);
    unsigned long found = 0;
    start_counting();
    for (int f = 0; f < FRAMES; f++)
    {
        move.m[12] = (double)(f % 8) - 4.0;
        found += rbtmath_aabb_test_volume(&bounds, &move, &volume) == RBTMATH_OVERLAP_PARTIAL;
        found += rbtmath_mesh_bvh_overlaps_volume(bvh, &move, &volume);
        found += !rbtmath_mesh_bvh_within_volume(bvh, &move, &volume);
    }
    stop_counting();
    CHECK(found == FRAMES * 3);
    report("Rabbittus Math's volume tests, a box, its mesh's overlap and within, a frame");

    // An instance BVH of 10,000 placements of the grid that move: each frame
    // 1% of them set and refitted, every eighth frame all of them set and
    // the tree rebuilt, then shapes overlapped and swept (the in-place calls
    // and the shape queries, rbtmath_bvh_queries_draft.h).
    enum
    {
        INSTANCES = 10000
    };
    static RbtDMat4 matrices[INSTANCES];
    static RBTMATH_BVH_INSTANCE instances[INSTANCES];
    static uint32_t indices_all[INSTANCES];
    for (uint32_t i = 0; i < INSTANCES; i++)
    {
        memset(&matrices[i], 0, sizeof(RbtDMat4));
        matrices[i].m[0] = matrices[i].m[5] = matrices[i].m[10] = 0.05;
        matrices[i].m[12] = (double)(i % 100);
        matrices[i].m[13] = (double)(i / 100);
        matrices[i].m[15] = 1.0;
        instances[i].mesh = bvh;
        instances[i].transform = &matrices[i];
        instances[i].id = i;
        instances[i].mask = 1;
        indices_all[i] = i;
    }
    RBTMATH_INSTANCE_BVH_DESC instance_desc;
    memset(&instance_desc, 0, sizeof(instance_desc));
    instance_desc.base.type = RBT_STRUCT_TYPE_MATH_INSTANCE_BVH_DESC;
    instance_desc.instances = instances;
    instance_desc.instance_count = INSTANCES;
    rbtmath_instance_bvh placed = NULL;
    CHECK(rbtmath_instance_bvh_create(&instance_desc, &placed) == RBT_RESULT_OK);
    if (!placed)
    {
        rbtmath_mesh_bvh_destroy(bvh);
        return;
    }
    unsigned long touches = 0;
    start_counting();
    for (int f = 0; f < FRAMES; f++)
    {
        for (uint32_t i = 0; i < INSTANCES; i++)
            matrices[i].m[14] = (double)((f + (int)i) % 3) * 0.1;
        if (f % 8 == 7)
        {
            CHECK(rbtmath_instance_bvh_set_instances(placed, indices_all, instances, INSTANCES, NULL) == RBT_RESULT_OK);
            rbtmath_instance_bvh_rebuild(placed);
        }
        else
        {
            CHECK(rbtmath_instance_bvh_set_instances(placed, indices_all + (f % 100) * 100, instances + (f % 100) * 100,
                                                    100, NULL) == RBT_RESULT_OK);
            rbtmath_instance_bvh_refit(placed);
        }
        touches += rbtmath_instance_bvh_get_cost(placed) > 0.0;
        for (int s = 0; s < 8; s++)
        {
            RBTMATH_SHAPE shape;
            memset(&shape, 0, sizeof(shape));
            shape.kind = (RBTMATH_SHAPE_KIND)(1 + s % 3);
            shape.center.x = 0.3 + (double)((f * 7 + s * 13) % 100);
            shape.center.y = 0.3 + (double)((f * 3 + s * 29) % 100);
            shape.center.z = 2.0;
            shape.rotation.w = 1.0;
            shape.radius = shape.kind == RBTMATH_SHAPE_KIND_BOX ? 0.0 : 0.2;
            shape.half_height = 0.3;
            shape.half_extents.x = shape.half_extents.y = shape.half_extents.z = 0.2;
            uint32_t list[16];
            touches += rbtmath_instance_bvh_overlaps_shape(placed, &shape, NULL);
            touches += rbtmath_instance_bvh_overlap_all(placed, &shape, NULL, list, 16) > 0;
            RBTMATH_SWEEP sweep;
            memset(&sweep, 0, sizeof(sweep));
            sweep.shape = shape;
            sweep.direction.z = -1.0;
            sweep.t_max = 10.0;
            RBTMATH_SWEEP_HIT hit, hits[4];
            touches += rbtmath_instance_bvh_sweep(placed, &sweep, NULL, &hit);
            touches += rbtmath_instance_bvh_sweep_all(placed, &sweep, NULL, hits, 4) > 0;
        }
    }
    stop_counting();
    CHECK(touches > 0);
    report("Rabbittus Math's instance BVH, 10,000 moving: set, refit or rebuild, and 8 shapes overlapped and swept a frame");
    rbtmath_instance_bvh_destroy(placed);
    rbtmath_mesh_bvh_destroy(bvh);

    // A box BVH of 100,000 solid boxes: set, refit, rebuild and every query.
    enum
    {
        BOXES = 100000
    };
    RBTMATH_BVH_BOX *boxes = (RBTMATH_BVH_BOX *)malloc(sizeof(RBTMATH_BVH_BOX) * BOXES);
    uint32_t *box_indices = (uint32_t *)malloc(sizeof(uint32_t) * BOXES);
    CHECK(boxes && box_indices);
    if (!boxes || !box_indices)
    {
        free(boxes);
        free(box_indices);
        return;
    }
    for (uint32_t i = 0; i < BOXES; i++)
    {
        double x = (double)(i % 316), y = (double)(i / 316 % 316), z = (double)(i / 99856);
        boxes[i].box.lo.x = x;
        boxes[i].box.lo.y = y;
        boxes[i].box.lo.z = z;
        boxes[i].box.hi.x = x + 0.5;
        boxes[i].box.hi.y = y + 0.5;
        boxes[i].box.hi.z = z + 0.5;
        boxes[i].id = i;
        boxes[i].mask = 1;
        box_indices[i] = i;
    }
    RBTMATH_BOX_BVH_DESC box_desc;
    memset(&box_desc, 0, sizeof(box_desc));
    box_desc.base.type = RBT_STRUCT_TYPE_MATH_BOX_BVH_DESC;
    box_desc.boxes = boxes;
    box_desc.box_count = BOXES;
    rbtmath_box_bvh box_bvh = NULL;
    CHECK(rbtmath_box_bvh_create(&box_desc, &box_bvh, NULL) == RBT_RESULT_OK);
    unsigned long met = 0;
    if (box_bvh)
    {
        start_counting();
        for (int f = 0; f < FRAMES; f++)
        {
            for (uint32_t i = 0; i < 1000; i++)
            {
                boxes[(f * 1000 + i) % BOXES].box.lo.z += 0.01;
                boxes[(f * 1000 + i) % BOXES].box.hi.z += 0.01;
            }
            CHECK(rbtmath_box_bvh_set_boxes(box_bvh, box_indices + (f * 1000) % BOXES, boxes + (f * 1000) % BOXES, 1000,
                                           NULL) == RBT_RESULT_OK);
            if (f % 16 == 15)
                rbtmath_box_bvh_rebuild(box_bvh);
            else
                rbtmath_box_bvh_refit(box_bvh);
            RBTMATH_RAY ray;
            memset(&ray, 0, sizeof(ray));
            ray.origin.x = 0.25 + (double)(f % 316);
            ray.origin.y = 0.25;
            ray.origin.z = 5.0;
            ray.direction.y = 1.0;
            ray.direction.z = -0.02;
            ray.t_max = 400.0;
            RBTMATH_BOX_HIT hit, hits[8];
            met += rbtmath_box_bvh_cast(box_bvh, &ray, NULL, &hit);
            met += rbtmath_box_bvh_cast_all(box_bvh, &ray, NULL, hits, 8) > 0;
            RBTMATH_SHAPE shape;
            memset(&shape, 0, sizeof(shape));
            shape.kind = RBTMATH_SHAPE_KIND_SPHERE;
            shape.center.x = 10.0 + f % 50;
            shape.center.y = 10.0;
            shape.center.z = 0.25;
            shape.radius = 2.0;
            uint32_t list[8];
            met += rbtmath_box_bvh_overlaps_shape(box_bvh, &shape, NULL);
            met += rbtmath_box_bvh_overlap_all(box_bvh, &shape, NULL, list, 8) > 0;
            RBTMATH_SWEEP sweep;
            memset(&sweep, 0, sizeof(sweep));
            sweep.shape = shape;
            sweep.shape.center.z = 6.0;
            sweep.direction.z = -1.0;
            sweep.t_max = 10.0;
            met += rbtmath_box_bvh_sweep(box_bvh, &sweep, NULL, &hit);
            met += rbtmath_box_bvh_sweep_all(box_bvh, &sweep, NULL, hits, 8) > 0;
        }
        stop_counting();
        CHECK(met > 0);
        report("Rabbittus Math's box BVH, 100,000 boxes, 1,000 set a frame, refit or rebuilt, every query");
        rbtmath_box_bvh_destroy(box_bvh);
    }
    free(box_indices);
    free(boxes);
}

// ---- Rabbittus Math's noise -------------------------------------------------------------
//
// Every call and kind over 10,000 places, plain and split across a pool's
// tasks: nothing allocates, on any path (rbtmathnoise.h, "Allocation").

enum { NOISE_PLACES = 10000 };
static double noise_places[NOISE_PLACES * 3];
static double noise_moved[NOISE_PLACES * 3];
static float noise_offsets[NOISE_PLACES * 3];
static float noise_values[NOISE_PLACES];
static float noise_gradients[NOISE_PLACES * 9];
static uint32_t noise_ids[NOISE_PLACES * 2];
static float noise_distances[NOISE_PLACES * 2];

static RBTMATH_NOISE_DESC noise_desc(uint32_t dims, RBTMATH_NOISE_KIND kind, RBTMATH_NOISE_FRACTAL fractal)
{
    RBTMATH_NOISE_DESC d;
    memset(&d, 0, sizeof(d));
    d.base.type = RBT_STRUCT_TYPE_MATH_NOISE_DESC;
    d.dimensions = dims;
    d.kind = kind;
    d.fractal = fractal;
    d.seed = 7;
    d.octaves = fractal == RBTMATH_NOISE_FRACTAL_SINGLE ? 1 : 6;
    d.frequency = 0.01;
    if (fractal != RBTMATH_NOISE_FRACTAL_SINGLE)
    {
        d.lacunarity = 2.0;
        d.gain = 0.5f;
    }
    if (fractal == RBTMATH_NOISE_FRACTAL_RIDGED)
        d.ridge_feedback = 2.0f;
    if (fractal == RBTMATH_NOISE_FRACTAL_ERODED)
        d.erosion = 1.0f;
    if (kind == RBTMATH_NOISE_KIND_CELLULAR)
    {
        d.cell_distance = RBTMATH_NOISE_CELL_DISTANCE_EUCLIDEAN;
        d.cell_return = RBTMATH_NOISE_CELL_RETURN_F2_MINUS_F1;
        d.cell_jitter = 1.0f;
    }
    if (kind == RBTMATH_NOISE_KIND_SIMPLEX && dims == 3)
        d.orientation = RBTMATH_NOISE_ORIENTATION_EVEN;
    return d;
}

typedef struct noise_frame
{
    const RBTMATH_NOISE_DESC *desc;
    int call;
} noise_frame;

// One call of the chosen kind over the items' range of places.
static void noise_call(const RBTMATH_NOISE_DESC *d, int call, uint32_t first, uint32_t end)
{
    uint32_t n = end - first, dims = d->dimensions;
    bool grads = d->fractal != RBTMATH_NOISE_FRACTAL_ERODED;
    if (call == 0)
        rbtmath_noise_compute_points(d, noise_places + (size_t)first * dims, n, noise_values + first,
                                     grads ? noise_gradients + (size_t)first * dims : NULL, NULL);
    else if (call == 1)
    {
        double origin[3] = {1e6, -2e5, 3e4};
        rbtmath_noise_compute_offsets(d, origin, noise_offsets + (size_t)first * dims, n, noise_values + first,
                                      grads ? noise_gradients + (size_t)first * dims : NULL, NULL);
    }
    else if (call == 2)
    {
        RBTMATH_NOISE_WARP_DESC w;
        memset(&w, 0, sizeof(w));
        w.base.type = RBT_STRUCT_TYPE_MATH_NOISE_WARP_DESC;
        w.field = d;
        w.amplitude = 4.0;
        rbtmath_noise_warp_points(&w, noise_places + (size_t)first * dims, n, noise_moved + (size_t)first * dims,
                                  grads ? noise_gradients + (size_t)first * dims * dims : NULL, NULL);
    }
}

static void noise_task(uint32_t first, uint32_t end, uint32_t worker, void *data)
{
    (void)worker;
    noise_frame *f = (noise_frame *)data;
    noise_call(f->desc, f->call, first, end);
}

static void test_noise(void)
{
    for (int i = 0; i < NOISE_PLACES * 3; i++)
    {
        noise_places[i] = (double)((i * 7919) % 20011) * 0.37 - 3700.0;
        noise_offsets[i] = (float)noise_places[i];
    }
    RBTJOBS_POOL_DESC pd;
    memset(&pd, 0, sizeof(pd));
    pd.base.type = RBT_STRUCT_TYPE_JOBS_POOL_DESC;
    pd.thread_count = 2;
    pd.max_tasks = 4;
    rbtjobs_pool pool = NULL;
    CHECK(rbtjobs_pool_create(&pd, &pool, NULL) == RBT_RESULT_OK);
    if (!pool)
        return;
    RBTJOBS_SCHEDULER scheduler;
    memset(&scheduler, 0, sizeof(scheduler));
    scheduler.base.type = RBT_STRUCT_TYPE_JOBS_SCHEDULER;
    CHECK(rbtjobs_pool_get_scheduler(pool, &scheduler) == RBT_RESULT_OK);
    static const char *kinds[] = {"", "gradient", "simplex", "cellular"};
    static const char *calls[] = {"points", "offsets", "a warp"};
    for (uint32_t dims = 2; dims <= 3; dims++)
        for (int kind = 1; kind <= 3; kind++)
            for (int fractal = 1; fractal <= 4; fractal++)
            {
                if (kind == RBTMATH_NOISE_KIND_CELLULAR && fractal > RBTMATH_NOISE_FRACTAL_FBM)
                    continue;
                RBTMATH_NOISE_DESC d = noise_desc(dims, (RBTMATH_NOISE_KIND)kind, (RBTMATH_NOISE_FRACTAL)fractal);
                for (int call = 0; call < 3; call++)
                    for (int pooled = 0; pooled < 2; pooled++)
                    {
                        noise_frame frame = {&d, call};
                        start_counting();
                        for (int f = 0; f < 4; f++)
                        {
                            if (pooled)
                                rbtjobs_run(&scheduler, noise_task, NOISE_PLACES, 512, &frame);
                            else
                                noise_call(&d, call, 0, NOISE_PLACES);
                        }
                        stop_counting();
                        char what[160];
                        snprintf(what, sizeof(what), "Rabbittus Math's noise, %uD %s fractal %d, %s over 10,000 places%s", dims,
                                 kinds[kind], fractal, calls[call], pooled ? " on a pool" : "");
                        report(what);
                    }
            }
    // The grid and the nearest cells.
    RBTMATH_NOISE_DESC d = noise_desc(2, RBTMATH_NOISE_KIND_GRADIENT, RBTMATH_NOISE_FRACTAL_FBM);
    RBTMATH_NOISE_GRID grid;
    memset(&grid, 0, sizeof(grid));
    grid.step[0] = grid.step[1] = 0.5;
    grid.count[0] = grid.count[1] = 100;
    grid.count[2] = 1;
    RBTMATH_NOISE_DESC c = noise_desc(3, RBTMATH_NOISE_KIND_CELLULAR, RBTMATH_NOISE_FRACTAL_SINGLE);
    c.cell_return = RBTMATH_NOISE_CELL_RETURN_UNKNOWN;
    start_counting();
    for (int f = 0; f < 4; f++)
    {
        rbtmath_noise_compute_grid(&d, &grid, noise_values, noise_gradients, NULL);
        rbtmath_noise_compute_nearest_cells(&c, noise_places, NOISE_PLACES, noise_distances, noise_ids, noise_gradients, NULL);
    }
    stop_counting();
    report("Rabbittus Math's noise, a 100 x 100 grid and 10,000 places' nearest cells");
    rbtjobs_pool_destroy(pool);
}

// ---- Rabbittus Math's elementary functions ------------------------------------------------
//
// Each batch call over 10,000 elements a frame: nothing allocates
// (rbtmathfunctions.h: no allocation, no state).

#define FUNCTION_ELEMENTS 10000
static double function_x[FUNCTION_ELEMENTS];
static double function_y[FUNCTION_ELEMENTS];
static double function_out[FUNCTION_ELEMENTS];

static void test_functions(void)
{
    for (int i = 0; i < FUNCTION_ELEMENTS; i++)
    {
        function_x[i] = (double)((i * 7919) % 20011) * 0.0005 + 0.001;
        function_y[i] = (double)((i * 104729) % 20011) * 0.0005 - 5.0;
    }
    static const char *const names[6] = {"tan", "atan", "atan2", "exp2", "exp", "log2"};
    for (int call = 0; call < 6; call++)
    {
        start_counting();
        for (int f = 0; f < FRAMES; f++)
        {
            switch (call)
            {
            case 0: CHECK(rbtmath_compute_tan(function_x, FUNCTION_ELEMENTS, function_out, NULL) == RBT_RESULT_OK); break;
            case 1: CHECK(rbtmath_compute_atan(function_x, FUNCTION_ELEMENTS, function_out, NULL) == RBT_RESULT_OK); break;
            case 2: CHECK(rbtmath_compute_atan2(function_y, function_x, FUNCTION_ELEMENTS, function_out, NULL) == RBT_RESULT_OK); break;
            case 3: CHECK(rbtmath_compute_exp2(function_y, FUNCTION_ELEMENTS, function_out, NULL) == RBT_RESULT_OK); break;
            case 4: CHECK(rbtmath_compute_exp(function_y, FUNCTION_ELEMENTS, function_out, NULL) == RBT_RESULT_OK); break;
            default: CHECK(rbtmath_compute_log2(function_x, FUNCTION_ELEMENTS, function_out, NULL) == RBT_RESULT_OK); break;
            }
        }
        stop_counting();
        char what[96];
        snprintf(what, sizeof(what), "Rabbittus Math's %s over 10,000 elements", names[call]);
        report(what);
    }
}

// ---- Rabbittus Math's position of the sun -----------------------------------------------
//
// 1,000 instants from one place a frame, each refraction: nothing allocates
// (rbtmathsolar.h, "Allocation").

enum { SOLAR_INSTANTS = 1000 };
static RBTMATH_SOLAR_INSTANT solar_instants[SOLAR_INSTANTS];
static RBTMATH_SOLAR_POSITION solar_positions[SOLAR_INSTANTS];

static void test_solar(void)
{
    for (int i = 0; i < SOLAR_INSTANTS; i++)
    {
        solar_instants[i].year        = 2024;
        solar_instants[i].month       = (uint16_t)(1 + i % 12);
        solar_instants[i].day         = (uint16_t)(1 + i % 28);
        solar_instants[i].utc_seconds = (double)((i * 7919) % 86400);
    }
    RBTMATH_SOLAR_POSITION_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type         = RBT_STRUCT_TYPE_MATH_SOLAR_POSITION_DESC;
    desc.latitude_degrees  = 51.5;
    desc.longitude_degrees = -0.1;
    desc.delta_t_seconds   = 69.0;
    start_counting();
    for (int f = 0; f < FRAMES; f++)
    {
        desc.refraction = f % 2 ? RBTMATH_SOLAR_REFRACTION_STANDARD : RBTMATH_SOLAR_REFRACTION_NONE;
        CHECK(rbtmath_solar_compute_positions(&desc, solar_instants, SOLAR_INSTANTS, solar_positions, NULL) == RBT_RESULT_OK);
    }
    stop_counting();
    report("Rabbittus Math's position of the sun at 1,000 instants");
}

// ---- Rabbittus Math's fog and baked noise volumes ---------------------------------------
//
// Each fog call over 4,096 points a frame, a WORLEY volume's slice baked and
// 4,096 places read from it: nothing allocates (rbtmathfog.h and
// rbtmathnoise.h, "Allocation").

#define FOG_POINTS 4096
static float fog_a[FOG_POINTS * 3];
static float fog_b[FOG_POINTS * 3];
static float fog_out[FOG_POINTS * 4];
static uint8_t fog_noise[16 * 16 * 16 * 4];

static void test_fog(void)
{
    for (int i = 0; i < FOG_POINTS * 3; i++)
    {
        fog_a[i] = (float)((i * 7919) % 20011) * 0.01f - 100.0f;
        fog_b[i] = (float)((i * 104729) % 20011) * 0.01f - 100.0f;
    }
    CHECK(rbtmath_noise_volume_bake(RBTMATH_NOISE_VOLUME_KIND_WORLEY, 1u, 16, 0, 16, fog_noise, NULL) == RBT_RESULT_OK);
    RBTMATH_HEIGHT_FOG plane;
    memset(&plane, 0, sizeof(plane));
    plane.kind         = RBTMATH_FOG_HEIGHT_KIND_PLANE;
    plane.up[1]        = 1.0f;
    plane.density      = 0.05f;
    plane.scale_height = 20.0f;
    RBTMATH_HEIGHT_FOG sphere = plane;
    sphere.kind               = RBTMATH_FOG_HEIGHT_KIND_SPHERE;
    sphere.up[1]              = 0.0f;
    sphere.base               = 60.0f;
    RBTMATH_FOG_VOLUME box;
    memset(&box, 0, sizeof(box));
    box.shape           = RBTMATH_FOG_VOLUME_SHAPE_BOX;
    box.half_extents[0] = box.half_extents[1] = box.half_extents[2] = 50.0f;
    box.edge            = 5.0f;
    box.density         = 0.1f;
    box.noise_strength  = 0.5f;
    box.noise_tile      = 10.0f;
    const float offset[3] = {0.25f, 0.5f, 0.75f};
    start_counting();
    for (int f = 0; f < FRAMES; f++)
    {
        CHECK(rbtmath_height_fog_compute_density(&plane, fog_a, FOG_POINTS, fog_out, NULL) == RBT_RESULT_OK);
        CHECK(rbtmath_height_fog_compute_transmittance(&plane, fog_a, fog_b, FOG_POINTS, fog_out, NULL) == RBT_RESULT_OK);
        CHECK(rbtmath_height_fog_compute_transmittance(&sphere, fog_a, fog_b, FOG_POINTS, fog_out, NULL) == RBT_RESULT_OK);
        CHECK(rbtmath_fog_volume_compute_density(&box, fog_noise, 16, offset, fog_a, FOG_POINTS, fog_out, NULL) == RBT_RESULT_OK);
        CHECK(rbtmath_noise_volume_sample(fog_noise, 16, fog_b, FOG_POINTS, fog_out, NULL) == RBT_RESULT_OK);
        if (f % 10 == 0)
            CHECK(rbtmath_noise_volume_bake(RBTMATH_NOISE_VOLUME_KIND_WORLEY, 1u, 16, (uint32_t)(f / 10) % 16, 1, fog_noise, NULL) == RBT_RESULT_OK);
    }
    stop_counting();
    report("Rabbittus Math's fog over 4,096 points, and a noise volume's slice baked and read");
}

// ---- Rabbittus Math's cloud layers ------------------------------------------------------
//
// A slice of each noise volume kind baked and 4,096 densities of a shell and
// a slab a frame: nothing allocates (rbtmathclouds.h, "Allocation").

static uint8_t cloud_base[16 * 16 * 16 * 4];
static uint8_t cloud_detail[16 * 16 * 16 * 4];
static uint8_t cloud_map[6 * 8 * 8 * 4];

static void test_clouds(void)
{
    for (int i = 0; i < FOG_POINTS * 3; i++)
        fog_a[i] = (float)((i * 7919) % 20011) * 0.01f - 100.0f;
    for (size_t i = 0; i < sizeof(cloud_map); i++)
        cloud_map[i] = (uint8_t)(i * 37u);
    CHECK(rbtmath_noise_volume_bake(RBTMATH_NOISE_VOLUME_KIND_PERLIN_WORLEY, 3u, 16, 0, 16, cloud_base, NULL) == RBT_RESULT_OK);
    CHECK(rbtmath_noise_volume_bake(RBTMATH_NOISE_VOLUME_KIND_WORLEY, 4u, 16, 0, 16, cloud_detail, NULL) == RBT_RESULT_OK);
    RBTMATH_CLOUD_SHAPE shape;
    memset(&shape, 0, sizeof(shape));
    shape.type_count     = 1;
    shape.profiles[1]    = 0.2f;
    shape.profiles[2]    = 0.7f;
    shape.profiles[3]    = 1.0f;
    shape.base_tile      = 40.0f;
    shape.detail_tile    = 9.0f;
    shape.erosion        = 0.4f;
    shape.billow_height  = 0.5f;
    shape.density_scale  = 1.0f;
    shape.coverage_scale = 1.0f;
    RBTMATH_CLOUD_BOUNDS shell;
    memset(&shell, 0, sizeof(shell));
    shell.kind      = RBTMATH_CLOUD_BOUNDS_KIND_SHELL;
    shell.bottom    = 60.0f;
    shell.top       = 120.0f;
    shell.cube_warp = RBTMATH_CLOUD_CUBE_WARP_EQUI_ANGULAR;
    RBTMATH_CLOUD_BOUNDS slab;
    memset(&slab, 0, sizeof(slab));
    slab.kind        = RBTMATH_CLOUD_BOUNDS_KIND_SLAB;
    slab.bottom      = -20.0f;
    slab.top         = 40.0f;
    slab.up[1]       = 1.0f;
    slab.map_axis[0] = 1.0f;
    slab.map_extent  = 150.0f;
    slab.map_address = RBTMATH_CLOUD_MAP_ADDRESS_REPEAT;
    RBTMATH_CLOUD_TEXELS texels = {cloud_base, 16, cloud_detail, 16, cloud_map, 8};
    RBTMATH_CLOUD_OFFSETS offsets;
    memset(&offsets, 0, sizeof(offsets));
    start_counting();
    for (int f = 0; f < FRAMES; f++)
    {
        offsets.base[0] = 0.01f * (float)f;
        CHECK(rbtmath_cloud_compute_density(&shape, &shell, &texels, &offsets, fog_a, FOG_POINTS, fog_out, NULL) == RBT_RESULT_OK);
        CHECK(rbtmath_cloud_compute_density(&shape, &slab, &texels, &offsets, fog_a, FOG_POINTS, fog_out, NULL) == RBT_RESULT_OK);
        if (f % 10 == 0)
        {
            CHECK(rbtmath_noise_volume_bake(RBTMATH_NOISE_VOLUME_KIND_PERLIN_WORLEY, 3u, 16, (uint32_t)(f / 10) % 16, 1, cloud_base, NULL) ==
                  RBT_RESULT_OK);
        }
    }
    stop_counting();
    report("Rabbittus Math's cloud densities over 4,096 points, a shell and a slab, and a base volume's slice baked");
}

// ---- Rabbittus Jobs ----------------------------------------------------------------------

static void sum_task(uint32_t first, uint32_t end, uint32_t worker, void *data)
{
    (void)worker;
    unsigned long *sums = (unsigned long *)data;
    for (uint32_t i = first; i < end; i++)
        sums[i] = i * 2u;
}

static void test_jobs(void)
{
    RBTJOBS_POOL_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_JOBS_POOL_DESC;
    desc.thread_count = 2;
    desc.max_tasks = 4;
    rbtjobs_pool pool = NULL;
    CHECK(rbtjobs_pool_create(&desc, &pool, NULL) == RBT_RESULT_OK);
    if (!pool)
        return;
    RBTJOBS_SCHEDULER scheduler;
    memset(&scheduler, 0, sizeof(scheduler));
    scheduler.base.type = RBT_STRUCT_TYPE_JOBS_SCHEDULER;
    CHECK(rbtjobs_pool_get_scheduler(pool, &scheduler) == RBT_RESULT_OK);
    static unsigned long sums[10000];
    for (int f = 0; f < 4; f++)
        CHECK(rbtjobs_run(&scheduler, sum_task, 10000, 64, sums) == RBT_RESULT_OK);
    start_counting();
    for (int f = 0; f < FRAMES; f++)
        rbtjobs_run(&scheduler, sum_task, 10000, 64, sums);
    stop_counting();
    CHECK(sums[9999] == 19998);
    report("Rabbittus Jobs' pool running a task of 10,000 items, the waiting thread counted");
    rbtjobs_pool_destroy(pool);
}

// A tree of tasks in one group, each enqueuing its two children into it
// (rbtjobs.h, RBTJOBS_SCHEDULER_GROUPS).
#define JOBS_TREE_COUNT 1000

struct JobsTree;

typedef struct JobsTreeNode
{
    struct JobsTree *tree;
    uint32_t id;
} JobsTreeNode;

typedef struct JobsTree
{
    const RBTJOBS_SCHEDULER_GROUPS *groups;
    void *group;
    void *user;
    JobsTreeNode nodes[JOBS_TREE_COUNT];
    uint8_t hits[JOBS_TREE_COUNT];
} JobsTree;

static void tree_task(uint32_t first, uint32_t end, uint32_t worker, void *data)
{
    (void)first;
    (void)end;
    JobsTreeNode *node = (JobsTreeNode *)data;
    JobsTree *tree = node->tree;
    tree->hits[node->id] = 1;
    for (uint32_t c = node->id * 2 + 1; c <= node->id * 2 + 2 && c < JOBS_TREE_COUNT; c++)
        tree->groups->group_enqueue(tree->group, worker, tree_task, 1, 1, &tree->nodes[c], tree->user);
}

static void test_job_groups(void)
{
    RBTJOBS_POOL_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_JOBS_POOL_DESC;
    desc.thread_count = 3;
    desc.max_tasks = 64;
    rbtjobs_pool pool = NULL;
    CHECK(rbtjobs_pool_create(&desc, &pool, NULL) == RBT_RESULT_OK);
    if (!pool)
        return;
    RBTJOBS_SCHEDULER scheduler;
    CHECK(rbtjobs_pool_get_scheduler(pool, &scheduler) == RBT_RESULT_OK);
    CHECK(scheduler.base.next != NULL);
    if (!scheduler.base.next)
    {
        rbtjobs_pool_destroy(pool);
        return;
    }
    static JobsTree tree;
    tree.groups = (const RBTJOBS_SCHEDULER_GROUPS *)scheduler.base.next;
    tree.user = scheduler.user;
    tree.group = tree.groups->group_create(scheduler.user);
    CHECK(tree.group != NULL);
    for (uint32_t i = 0; i < JOBS_TREE_COUNT; i++)
    {
        tree.nodes[i].tree = &tree;
        tree.nodes[i].id = i;
    }
    start_counting();
    for (int f = 0; f < 100; f++)
    {
        memset(tree.hits, 0, sizeof(tree.hits));
        tree.groups->group_enqueue(tree.group, 0, tree_task, 1, 1, &tree.nodes[0], tree.user);
        tree.groups->group_wait(tree.group, tree.user);
    }
    stop_counting();
    uint32_t ran = 0;
    for (uint32_t i = 0; i < JOBS_TREE_COUNT; i++)
        ran += tree.hits[i];
    CHECK(ran == JOBS_TREE_COUNT);
    report("Rabbittus Jobs' pool running a tree of 1,000 tasks in one group, 100 times, the waiting thread counted");
    tree.groups->group_destroy(tree.group, tree.user);
    rbtjobs_pool_destroy(pool);
}

// ---- Rabbittus Text ----------------------------------------------------------------------

static void test_text(const char *dir)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/rbttext_variable_abc.ttf", dir ? dir : ".");
    FILE *file = fopen(path, "rb");
    CHECK(file != NULL);
    if (!file)
        return;
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    unsigned char *font = (unsigned char *)malloc((size_t)size);
    CHECK(font && fread(font, 1, (size_t)size, file) == (size_t)size);
    fclose(file);
    RBTTEXT_FACE_DESC fd;
    memset(&fd, 0, sizeof(fd));
    fd.base.type = RBT_STRUCT_TYPE_TEXT_FACE_DESC;
    fd.data = font;
    fd.data_size = (uint64_t)size;
    fd.max_data_size = UINT64_MAX; // no caps: the test's own fonts
    fd.max_faces = UINT32_MAX;
    fd.max_tables = UINT32_MAX;
    fd.max_glyphs = UINT32_MAX;
    fd.max_axes = UINT32_MAX;
    rbttext_face face = NULL;
    CHECK(rbttext_face_create(&fd, &face, NULL) == RBT_RESULT_OK);
    RBTTEXT_CHAIN_DESC cd;
    memset(&cd, 0, sizeof(cd));
    cd.base.type = RBT_STRUCT_TYPE_TEXT_CHAIN_DESC;
    cd.faces = &face;
    cd.face_count = 1;
    rbttext_chain chain = NULL;
    CHECK(face && rbttext_chain_create(&cd, &chain, NULL) == RBT_RESULT_OK);
    rbttext_layout layout = NULL;
    CHECK(rbttext_layout_create(&layout) == RBT_RESULT_OK);
    if (chain && layout)
    {
        static const char label[] = "abc cab bca\nacb";
        RBTTEXT_LAYOUT_DESC ld;
        memset(&ld, 0, sizeof(ld));
        ld.base.type = RBT_STRUCT_TYPE_TEXT_LAYOUT_DESC;
        ld.chain = chain;
        ld.text = label;
        ld.text_size = (uint32_t)strlen(label);
        ld.direction = RBTTEXT_DIRECTION_LTR;
        ld.features = RBTTEXT_FEATURE_KERNING | RBTTEXT_FEATURE_LIGATURES;
        ld.em_size = 16.0f;
        ld.align = RBTTEXT_ALIGN_LEFT;
        ld.line_spacing = 1.0f;
        for (int f = 0; f < 4; f++)
            CHECK(rbttext_layout_build(layout, &ld, NULL) == RBT_RESULT_OK);
        start_counting();
        for (int f = 0; f < FRAMES; f++)
            rbttext_layout_build(layout, &ld, NULL);
        stop_counting();
        report("Rabbittus Text laying one label out again with the layout it keeps");
    }
    rbttext_layout_destroy(layout);
    rbttext_chain_destroy(chain);
    rbttext_face_destroy(face);

    // The variable 'a''s outline counted and filled, again after a first
    // draw, on a face of its own at its default, with no bitmaps: HarfBuzz,
    // linked in this executable, counts as ours too.
    face = NULL;
    CHECK(rbttext_face_create(&fd, &face, NULL) == RBT_RESULT_OK);
    uint32_t glyph = 0;
    static RBTTEXT_OUTLINE_SEGMENT segments[256];
    if (face && rbttext_face_find_glyph(face, 'a', &glyph) == RBT_RESULT_OK)
    {
        uint32_t count = 0;
        CHECK(rbttext_face_get_glyph_outline(face, glyph, 256, segments, 256, &count, NULL) == RBT_RESULT_OK);
        CHECK(count > 0);
        uint32_t wrong = 0;
        start_counting();
        for (int f = 0; f < FRAMES; f++)
        {
            uint32_t counted = 0, filled = 0;
            if (rbttext_face_get_glyph_outline(face, glyph, 256, NULL, 0, &counted, NULL) != RBT_RESULT_OK ||
                rbttext_face_get_glyph_outline(face, glyph, 256, segments, counted, &filled, NULL) != RBT_RESULT_OK ||
                counted != count || filled != count)
                wrong++;
        }
        stop_counting();
        CHECK(wrong == 0);
        report("Rabbittus Text taking one glyph's outline again, counted then filled");
    }
    rbttext_face_destroy(face);
    free(font);
}

int main(int argc, char **argv)
{
    if (!alloc_trace_available())
    {
        printf("rbtnoalloc_tests: no allocation hook on this platform or build (a sanitizer's heap): nothing "
               "measured\n");
        return 0;
    }
    test_hook_counts();
    test_audio();
    test_audio_streams(argc > 2 ? argv[2] : NULL);
    test_audio_spatial();
    test_bvh();
    test_noise();
    test_functions();
    test_solar();
    test_fog();
    test_clouds();
    test_jobs();
    test_job_groups();
    test_text(argc > 1 ? argv[1] : NULL);
    if (failures)
    {
        printf("rbtnoalloc_tests: %d failure(s)\n", failures);
        return 1;
    }
    printf("rbtnoalloc_tests: no allocation in any steady state\n");
    return 0;
}
