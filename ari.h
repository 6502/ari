#ifndef ARI_H
#define ARI_H

#include <stddef.h>

typedef struct ari_Encoder ari_Encoder;
typedef struct ari_Decoder ari_Decoder;

ari_Encoder *ari_new_encoder(void);
int ari_encode(ari_Encoder *enc, int bit, float p0);
void *ari_get_packed(ari_Encoder *enc);
void ari_free_encoder(ari_Encoder *enc);

ari_Decoder *ari_new_decoder(void *packed);
int ari_decode_bit(ari_Decoder *dec, float p0);
void ari_free_decoder(ari_Decoder *dec);

extern void *(*ari_alloc)(size_t);
extern void (*ari_free)(void *);

#endif
