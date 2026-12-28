/*
 * The interface between Kiln and extensions: native libraries that add components, Lua functions,
 * and events to a game. docs/extensions.md explains it.
 *
 * EXPERIMENTAL: this may still change with every release of Kiln. Kiln notices when an extension
 * was built for another version of it, and says so.
 *
 * This file is all that an extension needs. It is plain C, so that any language can use it.
 *
 * Rules for everything below:
 *   - What an extension gets from Kiln is only valid until the function it was called with returns.
 *     Kiln copies what it gets from an extension, so that can be freed right after the call.
 *   - Everything that needs a kiln_context works on the thread of the game, during a call from
 * Kiln. Other threads use post().
 *   - Exceptions and panics must not leave the extension. Catch them, and call fail().
 *   - Texts are UTF-8 and end with a zero, except for the text in a kiln_value, which has a size.
 */
#ifndef KILN_EXTENSION_H
#define KILN_EXTENSION_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Values: what goes between Kiln, Lua, and extensions. */

/* Refers to an entity. Stays safe to use after the entity is destroyed. */
typedef struct kiln_entity {
    uint32_t index;
    uint32_t generation;
} kiln_entity;

enum kiln_value_type {
    KILN_NOTHING = 0, /* nil in Lua */
    KILN_TRUTH = 1,   /* truth: 0 or 1 */
    KILN_NUMBER = 2,  /* number */
    KILN_TEXT = 3,    /* text, with count bytes. Can be any data, also with zeros */
    KILN_VECTOR = 4,  /* vector: a vec3 in Lua */
    KILN_ENTITY = 5,  /* entity */
    KILN_LIST = 6,    /* items, with count values */
    KILN_TABLE = 7    /* entries, with count names and values */
};

typedef struct kiln_value {
    int32_t type; /* kiln_value_type */
    uint32_t count;
    union {
        int32_t truth;
        double number;
        const char* text;
        float vector[3];
        kiln_entity entity;
        const struct kiln_value* items;
        const struct kiln_entry* entries;
    } as;
} kiln_value;

typedef struct kiln_entry {
    const char* name;
    kiln_value value;
} kiln_entry;

/* Where something is within something else: scaled first, then turned, and then moved. In meters,
   with Y up. */
typedef struct kiln_transform {
    float position[3];
    float rotation[4]; /* a quaternion: x, y, z, w */
    float scale[3];
} kiln_transform;

/* What an extension consists of. */

typedef struct kiln_setup kiln_setup;     /* only valid inside kiln_extension_main */
typedef struct kiln_context kiln_context; /* only valid inside the functions that get one */
typedef struct kiln_inbox kiln_inbox;     /* valid on every thread, until stop() returns */

/*
 * State is what start() returned. All of them are called on the thread of the game, never two at
 * the same time. Each may be null.
 */
typedef struct kiln_description {
    const char* name;    /* small letters, digits, and _. The table of its functions in Lua */
    const char* version; /* for people, such as "1.2.0" */
    const char* doc;     /* what it is for, in one sentence */

    /* A game begins, at tick 0. Also after a restart, so keep everything in the state, and nothing
       in static variables: a program can run several games. */
    void* (*start)(kiln_context* context);
    /* The game has ended, or starts again. Threads must have ended when this returns. Always called
       after start(), even if that failed. */
    void (*stop)(void* state);
    /* A scene was loaded, also the first one. All entities from before are gone. */
    void (*scene)(void* state, kiln_context* context);
    /* Something that was passed to post(), in the same order, at the start of the next tick. */
    void (*receive)(void* state, kiln_context* context, uint32_t kind, const void* data,
                    size_t size);
} kiln_description;

enum kiln_field_type {
    KILN_FIELD_TRUTH = 0,  /* true or false */
    KILN_FIELD_NUMBER = 1, /* a number with about 7 digits */
    KILN_FIELD_WHOLE = 2,  /* a whole number */
    KILN_FIELD_VECTOR = 3, /* [x, y, z] */
    KILN_FIELD_TEXT = 4,   /* a text */
    KILN_FIELD_CHOICE = 5  /* one of the options */
};

typedef struct kiln_field {
    const char* name;
    int32_t type; /* kiln_field_type */
    const char* doc;
    kiln_value initial; /* KILN_NOTHING for false, 0, [0, 0, 0], "", or the first option */
    double min;         /* no limits if min and max are both 0 */
    double max;
    const char* const* options;
    uint32_t option_count;
} kiln_field;

/* Kiln stores the components, loads and saves them with scenes, and checks them. */
typedef struct kiln_component {
    const char* name; /* the name of the extension, or that with _ and more behind it */
    const char* doc;
    const kiln_field* fields;
    uint32_t field_count;
} kiln_component;

/* When a step runs. The order within a tick is the order here. */
enum kiln_place {
    KILN_START_OF_TICK = 0,   /* after everything from post() was received */
    KILN_AFTER_SCRIPTS = 1,   /* after update() of all scripts */
    KILN_AFTER_ANIMATION = 2, /* bones have moved, physics has not */
    KILN_AFTER_PHYSICS = 3
};

typedef struct kiln_time {
    uint64_t tick;
    double seconds; /* since the game began. Less than the ticks took if it ran in slow motion */
    double dt;      /* of this tick. 0 while the game stands still */
    uint32_t seed;  /* for random numbers. The same seed must give the same game */
} kiln_time;

/* A Lua function. Returns its result with answer(), and mistakes with fail(). */
typedef void (*kiln_function)(void* state, kiln_context* context, const kiln_value* arguments,
                              uint32_t count);
typedef void (*kiln_step)(void* state, kiln_context* context);

/* What every extension needs. */

#define KILN_CORE "core.draft/2"

typedef struct kiln_core {
    /* Inside kiln_extension_main. Kiln reports what is wrong with any of it. */

    void (*describe)(kiln_setup* setup, const kiln_description* description);
    void (*add_component)(kiln_setup* setup, const kiln_component* component);
    /* A value that games can set next to the extension in project.json. */
    void (*add_setting)(kiln_setup* setup, const kiln_field* field);
    /* In Lua, name is in a table with the name of the extension. Usage shows how to call it, such
       as "face.speak(entity, text)". */
    void (*add_function)(kiln_setup* setup, const char* name, const char* usage, const char* doc,
                         kiln_function function);
    /* Scripts get it with a function named on_ and this name, which begins like the name of a
       component. Usage shows what it gets, such as "{socket, text}". */
    void (*add_event)(kiln_setup* setup, const char* name, const char* usage, const char* doc);
    /* Steps of several extensions at one place run in the order of project.json. */
    void (*add_step)(kiln_setup* setup, int32_t place, kiln_step step);

    /* Inside the functions that get a context. */

    void (*time)(kiln_context* context, kiln_time* time);
    /* Returns 0 if there is no such setting. */
    int32_t (*setting)(kiln_context* context, const char* name, kiln_value* value);
    /* For post(). Get it in start(), and give it to your threads. */
    kiln_inbox* (*inbox)(kiln_context* context);
    /* For whoever makes the game. */
    void (*log)(kiln_context* context, const char* text);
    /* Reports what went wrong, and how to fix it. In a Lua function, the script gets the error.
       Everywhere else, it stops the game, and the extension is not called again. */
    void (*fail)(kiln_context* context, const char* message, const char* hint);
    /* Sets the result of a Lua function. */
    void (*answer)(kiln_context* context, const kiln_value* value);
    /* Calls on_<event>(value) in the script of this entity, or in all scripts if entity is null.
       Not at once, but when all extensions are done with this place in the tick. */
    void (*send)(kiln_context* context, const kiln_entity* entity, const char* event,
                 const kiln_value* value);

    /* Returns 0 if there is no entity with this name. */
    int32_t (*find)(kiln_context* context, const char* name, kiln_entity* entity);
    /* Null if the entity is gone. */
    const char* (*name)(kiln_context* context, kiln_entity entity);
    /* All entities that have a component, which can be one of Kiln's too. */
    void (*entities_with)(kiln_context* context, const char* component,
                          const kiln_entity** entities, uint32_t* count);
    /* Any field of any component, by the names in `kiln schema`. Returns 0 if the entity is gone or
       has no such component. A name that does not exist and a value that does not fit are mistakes
       and fail, as with fail(). */
    int32_t (*read)(kiln_context* context, kiln_entity entity, const char* component,
                    const char* field, kiln_value* value);
    int32_t (*write)(kiln_context* context, kiln_entity entity, const char* component,
                     const char* field, const kiln_value* value);

    /* Where an entity is in the world, with everything that its parents do to it. Returns 0 if it
       is gone. */
    int32_t (*world_transform)(kiln_context* context, kiln_entity entity,
                               kiln_transform* transform);

    /* On every thread. */

    /* Hands over a copy of any data, which receive() gets at the start of the next tick. The
       meaning of kind is up to you. Returns 0 if more than 64 MB are waiting, because the game
       stands still. */
    int32_t (*post)(kiln_inbox* inbox, uint32_t kind, const void* data, size_t size);
} kiln_core;

/* Bones and blend shapes. */

#define KILN_POSE "pose.draft/1"

typedef struct kiln_bone {
    const char* name;
    int32_t parent;      /* comes before its children. -1 if the bone hangs on the entity itself */
    kiln_transform rest; /* in its parent */
} kiln_bone;

typedef struct kiln_shape {
    const char* name;
    float rest; /* its weight in the mesh file. 0 shows nothing of it, and 1 all of it */
} kiln_shape;

/* One object of a mesh file, such as the eyes of a character. */
typedef struct kiln_part {
    const char* name;
    /* The box around it at rest, in the space of the entity. */
    float low[3];
    float high[3];
    /* The bone that all of it follows, such as an eye. -1 without one, or if there are several. */
    int32_t bone;
    /* The blend shapes that it has, as places in the list of the model. */
    const uint32_t* shapes;
    uint32_t shape_count;
} kiln_part;

/* What can move in the mesh of an entity. */
typedef struct kiln_model {
    /* Another number means another model, so whatever was found out about it is no longer true.
       Entities with the same mesh and rig have the same number. Never 0. */
    uint64_t id;
    const kiln_bone* bones;
    uint32_t bone_count;
    /* Each name is here once, and moves all parts that have it. */
    const kiln_shape* shapes;
    uint32_t shape_count;
    const kiln_part* parts;
    uint32_t part_count;
} kiln_model;

/*
 * In every tick, the pose begins with what the animator does. Without an animator, it begins at
 * rest, and with the blend_shapes of the mesh component. What an extension writes is seen in this
 * tick only. So write in every tick, at KILN_AFTER_ANIMATION or later, and stop writing to let go.
 *
 * If several extensions write to the same entity, each reads what the one before has written.
 */
typedef struct kiln_pose {
    /* Quick enough to call in every tick, apart from the first time, when it reads the mesh file.
       Returns 0 if the entity is gone, or if nothing in its mesh can move. */
    int32_t (*model)(kiln_context* context, kiln_entity entity, kiln_model* model);
    /* The pose as it is now: each bone in its parent, and the weight of each blend shape. The
       counts must be those of the model. Bones or shapes can be null to leave them out. Returns 0
       in the same cases as model(). */
    int32_t (*read)(kiln_context* context, kiln_entity entity, kiln_transform* bones,
                    uint32_t bone_count, float* shapes, uint32_t shape_count);
    int32_t (*write)(kiln_context* context, kiln_entity entity, const kiln_transform* bones,
                     uint32_t bone_count, const float* shapes, uint32_t shape_count);
} kiln_pose;

/* What is heard. */

#define KILN_AUDIO "audio.draft/1"

/* All sounds have this many samples per second in Kiln, also those from files with another rate. */
#define KILN_SAMPLE_RATE 48000

/* What an entity plays through its audio_source. Places in it are counted in samples. */
typedef struct kiln_sound {
    /* A new number whenever something starts to play. Never 0. */
    uint64_t id;
    const char* clip; /* the path of the file, or "" for a sound that an extension makes */
    /* The first sample that has not been heard yet. The picture of this tick is seen while this one
       and those after it are heard. In a loop, it counts on and does not go back. */
    int64_t position;
    /* All that there is: of one round in a loop, or what an extension has made so far. */
    int64_t length;
    double pitch; /* how fast it plays: after a second, position is higher by this many times
                     KILN_SAMPLE_RATE */
    int32_t paused;
} kiln_sound;

/*
 * To listen, ask what an entity plays, and read it from where you stopped the last time. What comes
 * next can be read before it is heard. All of this follows the ticks of the game, so it is the same
 * every time, and also works without speakers. Volume and distance make no difference to it.
 * Sounds always play at full speed, also when the game is in slow motion or stands still.
 */
typedef struct kiln_audio {
    /* Returns 0 if the entity plays nothing. */
    int32_t (*playing)(kiln_context* context, kiln_entity entity, kiln_sound* sound);
    /* Reads any part of a sound as one channel, the middle of both if it has two. There is silence
       before its beginning, after its end, and where an extension has not made anything yet. Of
       a sound that an extension makes, only the last second stays. Returns 0 if the sound is
       over. */
    int32_t (*samples)(kiln_context* context, uint64_t sound, int64_t first, float* samples,
                       uint32_t count);

    /* Begins a sound that you make, and returns its number. The entity plays it through its
       audio_source, instead of what it has played before, so volume, place, and pausing work as
       usual. Rate is the number of samples per second, from 8000 to 192000, and channels are 1 or
       2. Returns 0 if the entity is gone or has no audio_source. */
    uint64_t (*stream)(kiln_context* context, kiln_entity entity, uint32_t rate, uint32_t channels);
    /* Adds samples to its end, from -1 to 1. Count is for each channel, and those of two channels
       take turns: left, right, left, right. It is first heard when there is a tenth of a second.
       If less than half of that is left to play, it stops at the end of what is there, and goes on
       when there is a tenth of a second again. Returns 0 and takes nothing if the sound is over,
       or if more than 5 minutes would be waiting to be heard. */
    int32_t (*feed)(kiln_context* context, uint64_t sound, const float* samples, uint32_t count);
    /* Nothing more comes: the sound ends when all of it was heard. Without this, it waits for more.
       Returns 0 if the sound is over. */
    int32_t (*finish)(kiln_context* context, uint64_t sound);
} kiln_audio;

/*
 * Returns a group of functions, such as the kiln_core for KILN_CORE and the kiln_pose for
 * KILN_POSE, or null if this Kiln does not have it. The result stays valid, so it can be kept in a
 * static variable.
 */
typedef const void* (*kiln_get)(kiln_setup* setup, const char* group);

#if defined(_WIN32)
#define KILN_EXPORT __declspec(dllexport)
#else
#define KILN_EXPORT __attribute__((visibility("default")))
#endif

/*
 * The one function that an extension must have. It says what the extension consists of, and does
 * nothing else, because Kiln also calls it to check a project. That can be more than once.
 */
KILN_EXPORT void kiln_extension_main(kiln_setup* setup, kiln_get get);

#ifdef __cplusplus
}
#endif

#endif
