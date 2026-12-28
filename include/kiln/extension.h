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

/* Animations. */

#define KILN_ANIMATION "animation.draft/1"

typedef struct kiln_clip {
    double seconds;
    int32_t loops;
} kiln_clip;

/* What the animator of an entity does. */
typedef struct kiln_playing {
    double seconds; /* how far into the animation it is */
    int32_t ended;  /* it has reached its end, and stays there */
} kiln_playing;

/*
 * Any moment of any animation, whether the entity plays it or not, and what it plays. To play
 * something, write to the fields of its animator, which moves on just before KILN_AFTER_ANIMATION.
 *
 * Animations have the same names as in the animator: a file, "#Name", or "meshes/other.glb#Name".
 * One that does not exist is a mistake, and fails, as with fail().
 */
typedef struct kiln_animation {
    /* Returns 0 if the entity is gone, or if nothing in its mesh can move. */
    int32_t (*clip)(kiln_context* context, kiln_entity entity, const char* animation,
                    kiln_clip* clip);
    /* The pose after this many seconds, as kiln_pose reads it. After its end, a loop goes on from
       the beginning, and anything else stays as it is. Returns 0 in the same cases as clip(). */
    int32_t (*sample)(kiln_context* context, kiln_entity entity, const char* animation,
                      double seconds, kiln_transform* bones, uint32_t bone_count, float* shapes,
                      uint32_t shape_count);
    /* Returns 0 if the entity has no animator, or one without an animation. */
    int32_t (*playing)(kiln_context* context, kiln_entity entity, kiln_playing* playing);
} kiln_animation;

/* The surfaces of meshes. */

#define KILN_MESH "mesh.draft/1"

/* A part of a mesh with one material. */
typedef struct kiln_surface {
    const char* name;    /* of the object in the mesh file. Several surfaces can have the same */
    const float* points; /* x, y, z of each, at rest, in the space of the entity */
    uint32_t point_count;
    const uint32_t* corners; /* the 3 points of each triangle, as places in the list of points */
    uint32_t corner_count;
    /* The 4 bones that move each point, as places in the list of the kiln_model, and how much.
       Together, that is 1. Null if no bones move it. */
    const uint32_t* bones;
    const float* weights;
} kiln_surface;

typedef struct kiln_mesh {
    /* All surfaces of the mesh of an entity, also if nothing in it can move. None if the entity is
       gone, has no mesh, or has a landscape. This reads the file, so ask once and keep what you
       make of it, for as long as the id of the kiln_model or the source of the mesh stays. */
    void (*surfaces)(kiln_context* context, kiln_entity entity, const kiln_surface** surfaces,
                     uint32_t* count);
} kiln_mesh;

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

/* Bodies and joints. */

#define KILN_PHYSICS "physics.draft/1"

/* What a body is. Also what it touches, and what rays find, as a sum of several. */
enum kiln_kind {
    KILN_STILL = 1,  /* never moves, such as the ground */
    KILN_DRIVEN = 2, /* only moves as the game says, such as a lift, and nothing can stop it */
    KILN_LOOSE = 4,  /* is moved by physics */
    KILN_SENSOR = 8, /* only notices what is there. Never together with another kind */
    KILN_OWN = 16    /* only for touches: other bodies that were added to the same entity */
};

enum kiln_solid_shape {
    KILN_BOX = 0,     /* with size */
    KILN_BALL = 1,    /* with radius */
    KILN_CAPSULE = 2, /* with radius and height, which is all of it, along its Y axis */
    KILN_HULL = 3     /* the smallest shape without dents around points, which are at least 4 */
};

typedef struct kiln_solid {
    int32_t shape; /* kiln_solid_shape */
    float size[3];
    float radius;
    float height;
    const float* points; /* x, y, z of each */
    uint32_t point_count;
} kiln_solid;

/* Where a body is in the world, and how it moves. */
typedef struct kiln_motion {
    float position[3];
    float rotation[4]; /* a quaternion: x, y, z, w */
    float velocity[3]; /* of its center of mass, in meters per second */
    float spin[3];     /* in radians per second around each axis of the world */
} kiln_motion;

/* What pushes a body: once, not over time. A force is this divided by the seconds of the tick. */
typedef struct kiln_push {
    float impulse[3]; /* at the center of mass, in newton seconds */
    float spin[3];    /* in newton meter seconds around each axis of the world */
} kiln_push;

/* What can change about a body that an extension has added. */
typedef struct kiln_handling {
    int32_t absent;   /* takes it out of the world. It keeps its place, and its joints let go */
    uint32_t touches; /* a sum of kiln_kind. Two bodies only touch if both of them say so */
    float gravity;    /* 1 is normal */
    float friction;
    float bounce;         /* 0 to 1 */
    float damping;        /* the share of its velocity that it loses in a second */
    float spin_damping;   /* the same for its spin */
    int32_t never_sleeps; /* otherwise, it stops being simulated when it has come to rest */
    /* How often the speeds and the places of bodies are corrected in each tick, up to 255. More
       makes long chains of joints firmer, and takes longer, also for all that it touches. With 0,
       it is as many as for other bodies: 10 and 2. */
    uint32_t speed_rounds;
    uint32_t place_rounds;
} kiln_handling;

typedef struct kiln_body {
    /* Rays and collisions find this entity. When it is gone, the body is gone too. */
    kiln_entity entity;
    kiln_solid solid;
    float mass;           /* in kilograms. With 0, it is KILN_DRIVEN: only write() moves it */
    const float* center;  /* x, y, z of its center of mass, or null for the middle of the solid */
    const float* inertia; /* how hard it is to turn around the x, y, and z of the body, in kg m2, or
                             null for that of the solid */
    kiln_motion motion;
    kiln_handling handling;
} kiln_body;

/* What a joint allows, and how its muscles or motors move it. For each axis of the joint. */
typedef struct kiln_drive {
    /* How far b can turn from where the frames are the same, in radians from -pi to pi. X is the
       twist, and Y and Z swing it to the sides. If low and high are the same, it cannot turn. */
    float low[3];
    float high[3];
    /* It tries to turn b at this speed within a, in radians per second, with at most this strength
       in newton meters. With a speed of 0, the strength is friction. */
    float speed[3];
    float strength[3];
} kiln_drive;

/* Holds a point of b to a point of a, so that it can only turn there. */
typedef struct kiln_joint {
    uint64_t a; /* 0 for the world */
    uint64_t b;
    /* The frame of the joint in each body: where it is, and how its axes are turned. */
    float a_position[3];
    float a_rotation[4];
    float b_position[3];
    float b_rotation[4];
    int32_t touch; /* whether a and b can touch. Most overlap where they meet, so use 0 */
    kiln_drive drive;
} kiln_joint;

/* Two bodies that touched in the last step of physics. All places where they do are one contact. */
typedef struct kiln_contact {
    uint64_t body;      /* the other one */
    kiln_entity entity; /* that it belongs to */
    float point[3];
    float normal[3];   /* away from the other */
    float impulse[3];  /* what the other did to this one in that step, with friction, in newton
                          seconds. Also when both are at rest: then it carries the weight */
    float velocity[3]; /* of the other at that point, just before */
} kiln_contact;

typedef struct kiln_hit {
    uint64_t body;
    kiln_entity entity;
    float point[3];
    float normal[3]; /* away from the body that was hit */
    float distance;  /* how far it got. In overlap(), how deep it is inside */
} kiln_hit;

/* What to look for. Null means everything except for sensors. */
typedef struct kiln_filter {
    uint32_t kinds;             /* a sum of kiln_kind */
    const kiln_entity* ignored; /* with all of their bodies */
    uint32_t ignored_count;
    /* Of what is KILN_LOOSE, these leave out what has less mass than this, in kilograms, and what
       is faster than this. With 0, neither matters. */
    float lightest;
    float fastest;
} kiln_filter;

/* Something that walks, as an upright capsule. */
typedef struct kiln_walk {
    float radius;
    float height;      /* all of it */
    float position[3]; /* of its lowest point */
    float velocity[3];
    float steepest; /* the slope of the ground that it can still stand on, in radians */
    float step;     /* how high the steps are that it climbs, and that it follows down */
} kiln_walk;

typedef struct kiln_walked {
    float position[3];
    float velocity[3]; /* what walls and the ground have left of it */
    int32_t on_floor;
    uint64_t floor; /* the body that it stands on, or 0 */
} kiln_walked;

typedef struct kiln_body_facts {
    kiln_entity entity;
    int32_t kind;    /* kiln_kind */
    float mass;      /* 0 if nothing can push it */
    float center[3]; /* its center of mass in the world */
} kiln_body_facts;

/*
 * Bodies have numbers, which are never 0 and never used again. There are two sorts:
 *   - The body of an entity with a collider. Scenes and scripts decide what it is like, so change
 *     its components for that. Here, it can be found, moved, pushed, and held with joints. A
 *     kinematic one follows the transform of its entity, so it does not keep a velocity.
 *   - Bodies that an extension adds to an entity, as many as it likes, such as those of its bones.
 *     They have no picture. Read where they are after physics, and move something along.
 *
 * What is gone does nothing: functions for one thing return 0 then, and those for many skip it.
 * Numbers that are not finite are mistakes, and fail, as with fail().
 */
typedef struct kiln_physics {
    /* The body of an entity with a collider, or 0. The same for as long as it has one. */
    uint64_t (*body)(kiln_context* context, kiln_entity entity);
    /* Returns 0 if the entity is gone, or if there is no room for more bodies. */
    uint64_t (*add_body)(kiln_context* context, const kiln_body* body);
    /* Only for bodies that you have added. Joints of a removed body are gone too. */
    int32_t (*remove_body)(kiln_context* context, uint64_t body);
    int32_t (*handle)(kiln_context* context, uint64_t body, const kiln_handling* handling);

    int32_t (*facts)(kiln_context* context, uint64_t body, kiln_body_facts* facts);
    /* These are for many bodies at once, and return how many of them are there. */
    uint32_t (*read)(kiln_context* context, const uint64_t* bodies, kiln_motion* motions,
                     uint32_t count);
    /* Puts bodies somewhere at once, without touching what is in between. Something KILN_DRIVEN
       that should push others needs a velocity instead, with which it keeps moving. */
    uint32_t (*write)(kiln_context* context, const uint64_t* bodies, const kiln_motion* motions,
                      uint32_t count);
    uint32_t (*push)(kiln_context* context, const uint64_t* bodies, const kiln_push* pushes,
                     uint32_t count);

    /* Returns its number, or 0 if a body is gone. At least one of them must be KILN_LOOSE. */
    uint64_t (*add_joint)(kiln_context* context, const kiln_joint* joint);
    int32_t (*remove_joint)(kiln_context* context, uint64_t joint);
    /* Quick enough for every joint in every tick. Returns how many of them are there. */
    uint32_t (*drive)(kiln_context* context, const uint64_t* joints, const kiln_drive* drives,
                      uint32_t count);

    /* Lets two bodies pass through each other, such as a hand and what it holds, or ends that. */
    int32_t (*ignore)(kiln_context* context, uint64_t a, uint64_t b, int32_t ignored);
    /* What a body touched in the last step of physics, hardest first, without sensors. */
    void (*contacts)(kiln_context* context, uint64_t body, const kiln_contact** contacts,
                     uint32_t* count);

    /* The first body between two points. Returns 0 if there is none. */
    int32_t (*ray)(kiln_context* context, const float from[3], const float to[3],
                   const kiln_filter* filter, kiln_hit* hit);
    /* The same for a solid that moves from its place by motion, without turning. What it already
       touches only stops it if it moves further into that. */
    int32_t (*sweep)(kiln_context* context, const kiln_solid* solid, const float position[3],
                     const float rotation[4], const float motion[3], const kiln_filter* filter,
                     kiln_hit* hit);
    /* Moves something for one tick, as a character walks: along walls, up and down slopes and
       steps, and along with the ground if that moves. It only stops at what is in the filter, and
       pushes nothing. Gravity is up to you. Returns 0 if the numbers make no sense, which is a
       mistake. */
    int32_t (*walk)(kiln_context* context, const kiln_walk* walk, const kiln_filter* filter,
                    kiln_walked* walked);
    /* All bodies that a solid touches, deepest first. */
    void (*overlap)(kiln_context* context, const kiln_solid* solid, const float position[3],
                    const float rotation[4], const kiln_filter* filter, const kiln_hit** hits,
                    uint32_t* count);
} kiln_physics;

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
