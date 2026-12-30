#pragma once
#include "data.h"
#include "math3.h"

enum { CARD_SLOT_LIMIT=1024 };
typedef enum { CHARACTER, CLOTHES, IMAGE, LEGACY, UNKNOWN, DAMAGED, CANNOT_OPEN } CardType;
typedef struct {
    Value clothes, sub, accessories, plugins, resolver;
} Outfit;
typedef struct {
    // Values and outfits borrow the mapped input until card_free.
    Bytes png;
    Value face, body, hair, parameter, status, plugins, resolver, outfits;
    Outfit *slots;
    int count, initial;
    bool legacy;
} Card;

// Classification for UI previews only. The worker validates the full payload.
CardType card_peek(Bytes src,Bytes *preview);
CardType card_read(Card *c, Bytes src);
void card_free(Card *c);
V3 vector(Value array,V3 fallback);
const char *card_error(CardType kind);
