#pragma once
#include "data.h"
#include "math3.h"

typedef enum { CHARACTER, CLOTHES, IMAGE, LEGACY, UNKNOWN, DAMAGED, CANNOT_OPEN } CardType;
typedef struct {
    Value clothes, sub, accessories;
} Outfit;
typedef struct {
    // Values and outfits borrow the mapped input until card_free.
    Bytes png;
    Value face, body, hair, parameter, plugins, resolver, outfits;
    Outfit *slots;
    int count, initial;
} Card;

CardType card_read(Card *c, Bytes src);
void card_free(Card *c);
V3 vector(Value array,V3 fallback);
const char *card_error(CardType kind);
