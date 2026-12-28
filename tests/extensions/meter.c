/* Tells a script when its entity gets higher than a goal. Shows components, settings, steps, and
   events, in plain C. docs/extensions.md goes through it. */
#include <kiln/extension.h>
#include <stdlib.h>

static const kiln_core* kiln;

/* Only counts, to have something to answer. */
typedef struct game {
    uint32_t reached;
} game;

static void* start(kiln_context* context) {
    (void)context;
    return calloc(1, sizeof(game));
}

static void stop(void* state) {
    free(state);
}

static kiln_value number(double value) {
    kiln_value result = {KILN_NUMBER, 0, {0}};
    result.as.number = value;
    return result;
}

/* Physics has just moved everything, so the heights are those of this tick. */
static void measure(void* state, kiln_context* context) {
    game* self = state;
    const kiln_entity* entities = NULL;
    uint32_t count = 0;
    kiln_value scale;
    if (!kiln->setting(context, "scale", &scale)) return;
    kiln->entities_with(context, "meter", &entities, &count);
    for (uint32_t i = 0; i < count; ++i) {
        kiln_value position;
        kiln_value goal;
        kiln_value before;
        if (!kiln->read(context, entities[i], "transform", "position", &position)) continue;
        if (!kiln->read(context, entities[i], "meter", "goal", &goal)) continue;
        if (!kiln->read(context, entities[i], "meter", "height", &before)) continue;
        const kiln_value height = number((double)position.as.vector[1] * scale.as.number);
        kiln->write(context, entities[i], "meter", "height", &height);
        if (before.as.number >= goal.as.number || height.as.number < goal.as.number) continue;
        ++self->reached;
        kiln->send(context, &entities[i], "meter_reached", &height);
    }
}

/* meter.count() -> number */
static void count_reached(void* state, kiln_context* context, const kiln_value* arguments,
                          uint32_t count) {
    const game* self = state;
    const kiln_value answer = number(self->reached);
    (void)arguments;
    if (count > 0) {
        kiln->fail(context, "count needs no arguments", "write meter.count()");
        return;
    }
    kiln->answer(context, &answer);
}

void kiln_extension_main(kiln_setup* setup, kiln_get get) {
    static const kiln_description description = {
        .name = "meter",
        .version = "1.0.0",
        .doc = "Tells scripts how high things are",
        .start = start,
        .stop = stop,
    };
    static const kiln_field fields[] = {
        {.name = "goal", .type = KILN_FIELD_NUMBER, .doc = "Height in meters to wait for"},
        {.name = "height", .type = KILN_FIELD_NUMBER, .doc = "Where it is now. Set by the meter"},
    };
    static const kiln_component component = {
        .name = "meter",
        .doc = "Calls on_meter_reached when the entity gets above a height",
        .fields = fields,
        .field_count = 2,
    };
    static const kiln_field scale = {
        .name = "scale",
        .type = KILN_FIELD_NUMBER,
        .doc = "Units per meter, such as 3.28 for feet",
        .initial = {KILN_NUMBER, 0, {.number = 1.0}},
        .min = 0.001,
        .max = 1000.0,
    };
    kiln = get(setup, KILN_CORE);
    if (kiln == NULL) return;
    kiln->describe(setup, &description);
    kiln->add_component(setup, &component);
    kiln->add_setting(setup, &scale);
    kiln->add_function(setup, "count", "meter.count() -> number",
                       "How many goals have been reached", count_reached);
    kiln->add_event(setup, "meter_reached", "height", "The entity has just reached its goal");
    kiln->add_step(setup, KILN_AFTER_PHYSICS, measure);
}
