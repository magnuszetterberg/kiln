/* Lets a chain of bones hang and swing, such as a tail, a ponytail, or a rope. Shows how to give an
   entity bodies of its own, hold them together with joints, and move bones along with them, in
   plain C. docs/extensions.md goes through it. */
#include <kiln/extension.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define MOST_LINKS 32

static const kiln_core* kiln;
static const kiln_pose* poses;
static const kiln_physics* physics;

/* What hangs on one entity. The first body moves with the animation, and holds all others. */
typedef struct chain {
    kiln_entity entity;
    uint64_t model;
    uint32_t links;
    uint32_t bones[MOST_LINKS];
    uint64_t bodies[MOST_LINKS + 1];
    int seen;
    struct chain* next;
} chain;

/* Room for the pose of the largest model so far. */
typedef struct game {
    chain* chains;
    kiln_transform* bones;
    uint32_t bone_room;
} game;

/* The quaternion a * b, which turns by b first, and then by a. */
static void multiply(const float a[4], const float b[4], float result[4]) {
    const float x = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
    const float y = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
    const float z = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
    const float w = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
    result[0] = x;
    result[1] = y;
    result[2] = z;
    result[3] = w;
}

static void turn(const float rotation[4], const float v[3], float result[3]) {
    const float x = 2.0f * (rotation[1] * v[2] - rotation[2] * v[1]);
    const float y = 2.0f * (rotation[2] * v[0] - rotation[0] * v[2]);
    const float z = 2.0f * (rotation[0] * v[1] - rotation[1] * v[0]);
    result[0] = v[0] + rotation[3] * x + rotation[1] * z - rotation[2] * y;
    result[1] = v[1] + rotation[3] * y + rotation[2] * x - rotation[0] * z;
    result[2] = v[2] + rotation[3] * z + rotation[0] * y - rotation[1] * x;
}

/* Where a bone is in the world, without its scale. */
static void place_of(const kiln_transform* entity, const kiln_model* model,
                     const kiln_transform* bones, int32_t bone, kiln_motion* place) {
    float position[3] = {0.0f, 0.0f, 0.0f};
    float rotation[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    for (; bone >= 0; bone = model->bones[bone].parent) {
        turn(bones[bone].rotation, position, position);
        for (int i = 0; i < 3; ++i) position[i] += bones[bone].position[i];
        multiply(bones[bone].rotation, rotation, rotation);
    }
    for (int i = 0; i < 3; ++i) position[i] *= entity->scale[i];
    turn(entity->rotation, position, place->position);
    for (int i = 0; i < 3; ++i) place->position[i] += entity->position[i];
    multiply(entity->rotation, rotation, place->rotation);
}

static double number(kiln_context* context, kiln_entity entity, const char* field) {
    kiln_value value;
    return kiln->read(context, entity, "dangle", field, &value) ? value.as.number : 0.0;
}

static void let_go(kiln_context* context, chain* self) {
    for (uint32_t i = 0; self->links > 0 && i <= self->links; ++i) {
        physics->remove_body(context, self->bodies[i]);
    }
    self->links = 0;
}

/* Finds the bones from the named one to the end, along the first child of each. */
static int find_bones(kiln_context* context, chain* self, const kiln_model* model) {
    kiln_value name;
    uint32_t bone = 0;
    if (!kiln->read(context, self->entity, "dangle", "bone", &name)) return 0;
    while (bone < model->bone_count && strcmp(model->bones[bone].name, name.as.text) != 0) ++bone;
    if (bone == model->bone_count) {
        kiln->fail(context, "a mesh with dangle has no bone of this name",
                   "kiln inspect lists the bones of a mesh file");
        return 0;
    }
    self->links = 0;
    self->bones[self->links++] = bone;
    /* Children come after their parents. */
    for (uint32_t i = bone + 1; i < model->bone_count && self->links < MOST_LINKS; ++i) {
        if (model->bones[i].parent == (int32_t)self->bones[self->links - 1]) {
            self->bones[self->links++] = i;
        }
    }
    return 1;
}

static void hang(kiln_context* context, chain* self, const kiln_model* model,
                 const kiln_transform* entity, const kiln_transform* bones) {
    const float radius = (float)number(context, self->entity, "thickness") * 0.5f;
    const float bend = (float)number(context, self->entity, "bend") * 0.0174533f;
    const float mass = (float)number(context, self->entity, "mass");
    float half[3] = {0.0f, 0.0f, 0.0f}; /* the way from a bone to the middle of its link */
    kiln_body body;
    if (!find_bones(context, self, model)) return;
    memset(&body, 0, sizeof(body));
    body.entity = self->entity;
    body.solid.shape = KILN_BALL;
    body.solid.radius = radius;
    /* The first one is at the parent of the first bone, touches nothing, and has no mass. */
    place_of(entity, model, bones, model->bones[self->bones[0]].parent, &body.motion);
    self->bodies[0] = physics->add_body(context, &body);
    body.handling.touches = KILN_STILL | KILN_DRIVEN | KILN_LOOSE;
    body.handling.gravity = 1.0f;
    body.handling.friction = 0.5f;
    body.handling.damping = 0.5f;
    body.handling.spin_damping = 2.0f;
    body.mass = mass / (float)self->links;
    body.center = half;
    for (uint32_t i = 0; i < self->links; ++i) {
        const kiln_transform* rest = &model->bones[self->bones[i]].rest;
        kiln_joint joint;
        place_of(entity, model, bones, (int32_t)self->bones[i], &body.motion);
        for (int k = 0; k < 3; ++k) {
            /* The last bone is as long as the one before it. */
            const uint32_t next = i + 1 < self->links ? i + 1 : i;
            half[k] = 0.5f * entity->scale[k] * model->bones[self->bones[next]].rest.position[k];
        }
        self->bodies[i + 1] = physics->add_body(context, &body);
        memset(&joint, 0, sizeof(joint));
        joint.a = self->bodies[i];
        joint.b = self->bodies[i + 1];
        for (int k = 0; k < 3; ++k) {
            joint.a_position[k] = rest->position[k] * entity->scale[k];
            joint.drive.low[k] = -bend;
            joint.drive.high[k] = bend;
            /* A little friction, so that it comes to rest. */
            joint.drive.strength[k] = 0.02f * mass * radius;
        }
        memcpy(joint.a_rotation, rest->rotation, sizeof(rest->rotation));
        joint.b_rotation[3] = 1.0f;
        physics->add_joint(context, &joint);
    }
}

static chain* chain_of(game* self, kiln_entity entity) {
    chain* found = self->chains;
    while (found != NULL &&
           (found->entity.index != entity.index || found->entity.generation != entity.generation)) {
        found = found->next;
    }
    if (found != NULL) return found;
    found = calloc(1, sizeof(chain));
    if (found == NULL) return NULL;
    found->entity = entity;
    found->next = self->chains;
    self->chains = found;
    return found;
}

/* The pose of an entity as it is now, in the bones of the game. */
static int read_pose(game* self, kiln_context* context, kiln_entity entity, kiln_model* model) {
    if (!poses->model(context, entity, model)) return 0;
    if (model->bone_count > self->bone_room) {
        void* bones = realloc(self->bones, model->bone_count * sizeof(kiln_transform));
        if (bones == NULL) return 0;
        self->bones = bones;
        self->bone_room = model->bone_count;
    }
    return poses->read(context, entity, self->bones, model->bone_count, NULL, 0);
}

/* Before physics: what holds a chain moves to where the animation has it now. It gets the speed
   that brings it there in one tick, so that it pulls the chain along. */
static void lead(void* state, kiln_context* context) {
    game* self = state;
    const kiln_entity* entities = NULL;
    uint32_t count = 0;
    kiln_time time;
    kiln->time(context, &time);
    kiln->entities_with(context, "dangle", &entities, &count);
    for (chain* c = self->chains; c != NULL; c = c->next) c->seen = 0;
    for (uint32_t i = 0; i < count; ++i) {
        kiln_transform entity;
        kiln_model model;
        kiln_motion now;
        kiln_motion goal;
        float back[4];
        float way[4];
        chain* c = chain_of(self, entities[i]);
        if (c == NULL || !read_pose(self, context, c->entity, &model)) continue;
        c->seen = 1;
        kiln->world_transform(context, c->entity, &entity);
        if (c->links == 0 || c->model != model.id) {
            let_go(context, c);
            c->model = model.id;
            hang(context, c, &model, &entity, self->bones);
            continue;
        }
        if (time.dt <= 0.0 || !physics->read(context, &c->bodies[0], &now, 1)) continue;
        place_of(&entity, &model, self->bones, model.bones[c->bones[0]].parent, &goal);
        /* The turn from here to there, as the axis times twice the sine of half the angle, which
           is nearly the angle. */
        for (int k = 0; k < 4; ++k) back[k] = k < 3 ? -now.rotation[k] : now.rotation[k];
        multiply(goal.rotation, back, way);
        for (int k = 0; k < 3; ++k) {
            now.velocity[k] = (goal.position[k] - now.position[k]) / (float)time.dt;
            now.spin[k] = (way[3] < 0.0f ? -2.0f : 2.0f) * way[k] / (float)time.dt;
        }
        physics->write(context, &c->bodies[0], &now, 1);
    }
    /* Entities that are gone, or have lost the component or the mesh. */
    for (chain** at = &self->chains; *at != NULL;) {
        chain* c = *at;
        if (c->seen) {
            at = &c->next;
            continue;
        }
        let_go(context, c);
        *at = c->next;
        free(c);
    }
}

/* After physics: the bones turn as their bodies did. */
static void follow(void* state, kiln_context* context) {
    game* self = state;
    for (chain* c = self->chains; c != NULL; c = c->next) {
        kiln_motion links[MOST_LINKS + 1];
        kiln_model model;
        if (c->links == 0 || !read_pose(self, context, c->entity, &model)) continue;
        if (physics->read(context, c->bodies, links, c->links + 1) != c->links + 1) continue;
        for (uint32_t i = 0; i < c->links; ++i) {
            float back[4];
            for (int k = 0; k < 4; ++k) {
                back[k] = k < 3 ? -links[i].rotation[k] : links[i].rotation[k];
            }
            multiply(back, links[i + 1].rotation, self->bones[c->bones[i]].rotation);
        }
        poses->write(context, c->entity, self->bones, model.bone_count, NULL, 0);
    }
}

static void* start(kiln_context* context) {
    (void)context;
    return calloc(1, sizeof(game));
}

static void stop(void* state) {
    game* self = state;
    while (self->chains != NULL) {
        chain* next = self->chains->next;
        free(self->chains);
        self->chains = next;
    }
    free(self->bones);
    free(self);
}

void kiln_extension_main(kiln_setup* setup, kiln_get get) {
    static const kiln_description description = {
        .name = "dangle",
        .version = "1.0.0",
        .doc = "Lets tails, hair, and ropes hang and swing",
        .start = start,
        .stop = stop,
    };
    static const kiln_field fields[] = {
        {.name = "bone",
         .type = KILN_FIELD_TEXT,
         .doc = "Name of the first bone that hangs. Those below it follow"},
        {.name = "mass",
         .type = KILN_FIELD_NUMBER,
         .doc = "Of all that hangs, in kilograms",
         .initial = {KILN_NUMBER, 0, {.number = 1.0}},
         .min = 0.01,
         .max = 1000.0},
        {.name = "thickness",
         .type = KILN_FIELD_NUMBER,
         .doc = "In meters",
         .initial = {KILN_NUMBER, 0, {.number = 0.1}},
         .min = 0.01,
         .max = 10.0},
        {.name = "bend",
         .type = KILN_FIELD_NUMBER,
         .doc = "How far each bone can turn from its rest, in degrees",
         .initial = {KILN_NUMBER, 0, {.number = 60.0}},
         .min = 1.0,
         .max = 179.0},
    };
    static const kiln_component component = {
        .name = "dangle",
        .doc = "Lets a chain of bones of the entity's mesh hang and swing",
        .fields = fields,
        .field_count = 4,
    };
    kiln = get(setup, KILN_CORE);
    poses = get(setup, KILN_POSE);
    physics = get(setup, KILN_PHYSICS);
    if (kiln == NULL || poses == NULL || physics == NULL) return;
    kiln->describe(setup, &description);
    kiln->add_component(setup, &component);
    kiln->add_step(setup, KILN_AFTER_ANIMATION, lead);
    kiln->add_step(setup, KILN_AFTER_PHYSICS, follow);
}
