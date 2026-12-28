/* Sways a bone back and forth on top of any animation, and a blend shape along with it, such as a
   head that is never quite still. Shows how to change a pose, in plain C. docs/extensions.md goes
   through it. */
#include <kiln/extension.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static const kiln_core* kiln;
static const kiln_pose* poses;

/* Room for the pose of the largest model so far. */
typedef struct game {
    kiln_transform* bones;
    float* shapes;
    uint32_t bone_room;
    uint32_t shape_room;
} game;

static void* start(kiln_context* context) {
    (void)context;
    return calloc(1, sizeof(game));
}

static void stop(void* state) {
    game* self = state;
    free(self->bones);
    free(self->shapes);
    free(self);
}

static int make_room(game* self, const kiln_model* model) {
    if (model->bone_count > self->bone_room) {
        void* bones = realloc(self->bones, model->bone_count * sizeof(kiln_transform));
        if (bones == NULL) return 0;
        self->bones = bones;
        self->bone_room = model->bone_count;
    }
    if (model->shape_count > self->shape_room) {
        void* shapes = realloc(self->shapes, model->shape_count * sizeof(float));
        if (shapes == NULL) return 0;
        self->shapes = shapes;
        self->shape_room = model->shape_count;
    }
    return 1;
}

/* Turns something around its own X axis, on top of how it is turned already: rotation * turn. */
static void turn_around_x(float rotation[4], double radians) {
    const float s = (float)sin(radians / 2.0);
    const float c = (float)cos(radians / 2.0);
    const float x = rotation[0];
    const float y = rotation[1];
    const float z = rotation[2];
    const float w = rotation[3];
    rotation[0] = x * c + w * s;
    rotation[1] = y * c + z * s;
    rotation[2] = z * c - y * s;
    rotation[3] = w * c - x * s;
}

static void sway(game* self, kiln_context* context, kiln_entity entity, double seconds) {
    kiln_model model;
    kiln_value bone;
    kiln_value degrees;
    kiln_value period;
    kiln_value shape;
    uint32_t i;
    if (!kiln->read(context, entity, "sway", "bone", &bone)) return;
    if (!kiln->read(context, entity, "sway", "degrees", &degrees)) return;
    if (!kiln->read(context, entity, "sway", "seconds", &period)) return;
    if (!kiln->read(context, entity, "sway", "shape", &shape)) return;
    /* The mesh cannot move, or is not there yet. */
    if (!poses->model(context, entity, &model)) return;
    if (!make_room(self, &model)) return;
    if (!poses->read(context, entity, self->bones, model.bone_count, self->shapes,
                     model.shape_count)) {
        return;
    }
    const double wave = sin(seconds / period.as.number * 6.283185307179586);
    if (bone.count > 0) {
        for (i = 0; i < model.bone_count && strcmp(model.bones[i].name, bone.as.text) != 0;) ++i;
        if (i == model.bone_count) {
            kiln->fail(context, "a mesh with sway has no bone of this name",
                       "kiln inspect lists the bones of a mesh file");
            return;
        }
        turn_around_x(self->bones[i].rotation, wave * degrees.as.number * 0.017453292519943295);
    }
    for (i = 0; i < model.shape_count; ++i) {
        if (strcmp(model.shapes[i].name, shape.as.text) != 0) continue;
        self->shapes[i] = (float)(0.5 + 0.5 * wave);
    }
    poses->write(context, entity, self->bones, model.bone_count, self->shapes, model.shape_count);
}

/* The animation has just set the pose of this tick. It never has the changes of the last one. */
static void sway_all(void* state, kiln_context* context) {
    const kiln_entity* entities = NULL;
    uint32_t count = 0;
    kiln_time time;
    kiln->time(context, &time);
    kiln->entities_with(context, "sway", &entities, &count);
    for (uint32_t i = 0; i < count; ++i) sway(state, context, entities[i], time.seconds);
}

void kiln_extension_main(kiln_setup* setup, kiln_get get) {
    static const kiln_description description = {
        .name = "sway",
        .version = "1.0.0",
        .doc = "Keeps bones and blend shapes moving a little",
        .start = start,
        .stop = stop,
    };
    static const kiln_field fields[] = {
        {.name = "bone", .type = KILN_FIELD_TEXT, .doc = "Name of the bone that sways, or empty"},
        {.name = "degrees",
         .type = KILN_FIELD_NUMBER,
         .doc = "How far it turns to each side, around its own X axis",
         .initial = {KILN_NUMBER, 0, {.number = 5.0}}},
        {.name = "seconds",
         .type = KILN_FIELD_NUMBER,
         .doc = "How long it takes to be back again",
         .initial = {KILN_NUMBER, 0, {.number = 4.0}},
         .min = 0.1,
         .max = 1000.0},
        {.name = "shape",
         .type = KILN_FIELD_TEXT,
         .doc = "Name of a blend shape that goes along, from 0 to 1, or empty"},
    };
    static const kiln_component component = {
        .name = "sway",
        .doc = "Sways a bone of the entity's mesh, on top of its animation",
        .fields = fields,
        .field_count = 4,
    };
    kiln = get(setup, KILN_CORE);
    poses = get(setup, KILN_POSE);
    if (kiln == NULL || poses == NULL) return;
    kiln->describe(setup, &description);
    kiln->add_component(setup, &component);
    kiln->add_step(setup, KILN_AFTER_ANIMATION, sway_all);
}
