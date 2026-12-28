/* A parrot: it listens to what another entity plays, and repeats it in a higher voice when that is
   over. Shows how to listen, and how to play a sound of its own, in plain C. */
#include <kiln/extension.h>
#include <stdlib.h>
#include <string.h>

/* It only remembers this much, a minute. */
#define MOST (60 * KILN_SAMPLE_RATE)
/* What it reads and plays in one tick, at most. */
#define PART 4096

static const kiln_core* kiln;
static const kiln_audio* audio;

typedef struct parrot {
    kiln_entity entity;
    uint64_t heard;   /* the sound that it listens to, or 0 */
    int64_t position; /* where it goes on listening */
    float* memory;
    uint32_t size;
    uint64_t said; /* its own sound, or 0 */
    uint32_t repeated;
} parrot;

typedef struct game {
    parrot* parrots;
    uint32_t count;
} game;

static void* start(kiln_context* context) {
    (void)context;
    return calloc(1, sizeof(game));
}

static void forget(game* self) {
    for (uint32_t i = 0; i < self->count; ++i) free(self->parrots[i].memory);
    free(self->parrots);
    self->parrots = NULL;
    self->count = 0;
}

static void stop(void* state) {
    forget(state);
    free(state);
}

/* The entities from before are gone, and their sounds too. */
static void scene(void* state, kiln_context* context) {
    (void)context;
    forget(state);
}

static parrot* find(game* self, kiln_entity entity) {
    for (uint32_t i = 0; i < self->count; ++i) {
        const kiln_entity known = self->parrots[i].entity;
        if (known.index == entity.index && known.generation == entity.generation) {
            return &self->parrots[i];
        }
    }
    parrot* parrots = realloc(self->parrots, (self->count + 1) * sizeof(parrot));
    if (parrots == NULL) return NULL;
    self->parrots = parrots;
    parrot* added = &parrots[self->count++];
    memset(added, 0, sizeof(*added));
    added->entity = entity;
    return added;
}

/* Remembers what is heard, and a tenth of a second ahead of that. Otherwise it would miss the end,
   because a sound that is over cannot be read any more. */
static void listen(parrot* self, kiln_context* context, const kiln_sound* sound) {
    if (sound->id != self->heard) {
        self->heard = sound->id;
        self->position = 0;
        self->size = 0;
    }
    int64_t end = sound->position + KILN_SAMPLE_RATE / 10;
    /* What another extension makes may not be there yet. */
    if (sound->position <= sound->length && end > sound->length) end = sound->length;
    while (self->position < end && self->size < MOST) {
        int64_t count = end - self->position;
        if (count > PART) count = PART;
        if (count > MOST - self->size) count = MOST - self->size;
        float* memory = realloc(self->memory, (self->size + (size_t)count) * sizeof(float));
        if (memory == NULL) return;
        self->memory = memory;
        if (!audio->samples(context, sound->id, self->position, memory + self->size,
                            (uint32_t)count)) {
            return;
        }
        self->position += count;
        self->size += (uint32_t)count;
    }
}

/* Plays what it remembers, a part in every tick. It says that there are more samples in a second
   than there were, which makes the voice higher. */
static void repeat(parrot* self, kiln_context* context, double pitch) {
    if (self->said == 0) {
        self->said = audio->stream(context, self->entity, (uint32_t)(KILN_SAMPLE_RATE * pitch), 1);
        self->repeated = 0;
        if (self->said == 0) return;
    }
    uint32_t count = self->size - self->repeated;
    if (count > PART) count = PART;
    if (!audio->feed(context, self->said, self->memory + self->repeated, count)) {
        /* A script has stopped it, or the entity plays something else. */
        self->size = 0;
        self->said = 0;
        return;
    }
    self->repeated += count;
    if (self->repeated < self->size) return;
    audio->finish(context, self->said);
    self->size = 0;
    self->said = 0;
}

static void step(void* state, kiln_context* context) {
    const kiln_entity* entities = NULL;
    uint32_t count = 0;
    kiln->entities_with(context, "parrot", &entities, &count);
    for (uint32_t i = 0; i < count; ++i) {
        kiln_value name;
        kiln_value pitch;
        kiln_entity other;
        kiln_sound sound;
        parrot* self = find(state, entities[i]);
        if (self == NULL) return;
        if (!kiln->read(context, entities[i], "parrot", "listens_to", &name)) continue;
        if (!kiln->read(context, entities[i], "parrot", "pitch", &pitch)) continue;
        if (!kiln->find(context, name.as.text, &other)) {
            kiln->fail(context, "the entity that a parrot listens to does not exist",
                       "set parrot.listens_to to the name of an entity with an audio_source");
            return;
        }
        if (audio->playing(context, other, &sound) && self->said == 0) {
            listen(self, context, &sound);
        } else if (self->size > 0) {
            repeat(self, context, pitch.as.number);
        }
    }
}

void kiln_extension_main(kiln_setup* setup, kiln_get get) {
    static const kiln_description description = {
        .name = "parrot",
        .version = "1.0.0",
        .doc = "Repeats what it hears",
        .start = start,
        .stop = stop,
        .scene = scene,
    };
    static const kiln_field fields[] = {
        {.name = "listens_to", .type = KILN_FIELD_TEXT, .doc = "Name of the entity it repeats"},
        {.name = "pitch",
         .type = KILN_FIELD_NUMBER,
         .doc = "How much higher its voice is",
         .initial = {KILN_NUMBER, 0, {.number = 1.5}},
         .min = 0.5,
         .max = 3.0},
    };
    static const kiln_component component = {
        .name = "parrot",
        .doc = "Repeats what another entity plays through the entity's own audio_source",
        .fields = fields,
        .field_count = 2,
    };
    kiln = get(setup, KILN_CORE);
    audio = get(setup, KILN_AUDIO);
    if (kiln == NULL || audio == NULL) return;
    kiln->describe(setup, &description);
    kiln->add_component(setup, &component);
    kiln->add_step(setup, KILN_AFTER_SCRIPTS, step);
}
