#include "storage.h"

#include <stddef.h>
#include <stdint.h>

// Single translation unit for all storage implementation.
#include "fonts.c"
#include "gfx.c"
#include "post_processing.c"
#include "rawPuppets.c"
#include "scrollers.c"
#include "sprites.c"

static const size_t raw_puppets_count =
    sizeof(rawPuppets) / sizeof(rawPuppets[0]);
static const size_t scrollers_count =
    sizeof(scrollers) / sizeof(scrollers[0]);
static const size_t sprite_sheet_count =
    sizeof(spriteSheet) / sizeof(spriteSheet[0]);

const e3d_Font *get_font(uint8_t index) { return &fonts[index]; }

const e3d_Image *get_image(uint8_t image_index) {
  return &images[image_index];
}

const e3d_Model *get_model(uint8_t model_index) {
  return &models[model_index];
}

const uint32_t *get_effect_table(uint8_t effect_index) {
  return effects[effect_index];
}

const uint32_t get_effect_table_element(uint8_t effect_index,
                                        uint32_t e_index) {
  return effects[effect_index][e_index];
}

const e3d_RawPuppet *get_raw_puppet(uint8_t puppetIndex) {
  if (puppetIndex >= raw_puppets_count)
    return NULL;
  return &rawPuppets[puppetIndex];
}

const e3d_Scroller *get_scroller_by_index(uint8_t index) {
  if (index >= scrollers_count)
    return NULL;
  return &scrollers[index];
}

const e3d_Sprite *get_sprite(uint8_t sprite_index) {
  if (sprite_index >= sprite_sheet_count)
    return NULL;
  return &spriteSheet[sprite_index];
}

static e3d_IStorage storage = {
    .get_font = get_font,
    .get_image = get_image,
    .get_model = get_model,
    .get_effect_table = get_effect_table,
    .get_effect_table_element = get_effect_table_element,
    .get_raw_puppet = get_raw_puppet,
    .get_scroller_by_index = get_scroller_by_index,
    .get_sprite = get_sprite,
};

const e3d_IStorage *get_storage(void) { return &storage; }
