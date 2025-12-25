#include "ari.h"
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#define BITS 32
#define MAX_RANGE (1ULL << BITS)
#define HALF (MAX_RANGE >> 1)
#define QUARTER (MAX_RANGE >> 2)

static void *default_alloc(size_t size) {
    return malloc(size);
}

static void default_free(void *ptr) {
    free(ptr);
}

void *(*ari_alloc)(size_t) = default_alloc;
void (*ari_free)(void *) = default_free;

struct ari_Encoder {
    uint64_t low;
    uint64_t high;
    uint32_t pending;
    uint8_t *data;
    size_t bit_count;
    size_t byte_capacity;
    size_t input_count;
};

struct ari_Decoder {
    uint64_t low;
    uint64_t high;
    uint64_t z;
    const uint8_t *data;
    size_t bit_pos;
    size_t unpacked_size;
    size_t decoded_count;
};

static int append_bit(ari_Encoder *enc, int bit) {
    size_t byte_pos = 24 + enc->bit_count / 8;
    size_t bit_pos = enc->bit_count % 8;

    if (byte_pos + 1 > enc->byte_capacity) {
        size_t new_cap = enc->byte_capacity ? enc->byte_capacity * 2 : 1024;
        while (byte_pos + 1 > new_cap) {
            new_cap *= 2;
        }
        uint8_t *new_data = ari_alloc(new_cap);
        if (!new_data) {
            ari_free(enc->data);
            ari_free(enc);
            return -1;
        }
        memset(new_data, 0, new_cap);
        if (enc->data) {
            size_t used_bytes = 24 + (enc->bit_count + 7) / 8;
            memcpy(new_data, enc->data, used_bytes);
            ari_free(enc->data);
        }
        enc->data = new_data;
        enc->byte_capacity = new_cap;
    }

    if (bit) {
        enc->data[byte_pos] |= (1 << (7 - bit_pos));
    }
    enc->bit_count++;
    return 0;
}

ari_Encoder *ari_new_encoder(void) {
    ari_Encoder *enc = ari_alloc(sizeof(ari_Encoder));
    if (!enc) return NULL;

    enc->byte_capacity = 1024;
    enc->data = ari_alloc(enc->byte_capacity);
    if (!enc->data) {
        ari_free(enc);
        return NULL;
    }
    memset(enc->data, 0, enc->byte_capacity);

    enc->low = 0;
    enc->high = MAX_RANGE;
    enc->pending = 0;
    enc->bit_count = 0;
    enc->input_count = 0;
    return enc;
}

int ari_encode(ari_Encoder *enc, int bit, float p0) {
    uint64_t range = enc->high - enc->low;
    uint64_t m = enc->low + (uint64_t)(range * p0);
    if (m <= enc->low) m = enc->low + 1;
    if (m >= enc->high) m = enc->high - 1;

    if (bit == 0) {
        enc->high = m;
    } else {
        enc->low = m;
    }

    enc->input_count++;

    while (1) {
        if (enc->high <= HALF) {
            if (append_bit(enc, 0) < 0) return -1;
            for (uint32_t i = 0; i < enc->pending; i++) {
                if (append_bit(enc, 1) < 0) return -1;
            }
            enc->pending = 0;
        } else if (enc->low >= HALF) {
            if (append_bit(enc, 1) < 0) return -1;
            for (uint32_t i = 0; i < enc->pending; i++) {
                if (append_bit(enc, 0) < 0) return -1;
            }
            enc->pending = 0;
            enc->low -= HALF;
            enc->high -= HALF;
        } else if (enc->low >= QUARTER && enc->high <= HALF + QUARTER) {
            enc->pending++;
            enc->low -= QUARTER;
            enc->high -= QUARTER;
        } else {
            break;
        }
        enc->low <<= 1;
        enc->high <<= 1;
    }

    return 1;
}

void *ari_get_packed(ari_Encoder *enc) {
    enc->pending++;
    if (enc->low < QUARTER) {
        append_bit(enc, 0);
        for (uint32_t i = 0; i < enc->pending; i++) {
            append_bit(enc, 1);
        }
    } else {
        append_bit(enc, 1);
        for (uint32_t i = 0; i < enc->pending; i++) {
            append_bit(enc, 0);
        }
    }

    size_t byte_count = (enc->bit_count + 7) / 8;
    size_t packed_size = 24 + byte_count;

    uint64_t size_val = packed_size;
    memcpy(enc->data, &size_val, 8);

    uint8_t magic[8] = {0x61, 0x72, 0x69, 0x1a, 0x00, 0x00, 0x00, 0x00};
    memcpy(enc->data + 8, magic, 8);

    uint64_t unpacked_size = enc->input_count;
    memcpy(enc->data + 16, &unpacked_size, 8);

    void *result = enc->data;
    enc->data = NULL;
    return result;
}

void ari_free_encoder(ari_Encoder *enc) {
    if (enc) {
        if (enc->data) {
            ari_free(enc->data);
        }
        ari_free(enc);
    }
}

static int read_bit(ari_Decoder *dec) {
    size_t byte_idx = dec->bit_pos / 8;
    size_t bit_idx = dec->bit_pos % 8;
    dec->bit_pos++;
    return (dec->data[byte_idx] >> (7 - bit_idx)) & 1;
}

ari_Decoder *ari_new_decoder(void *packed) {
    if (!packed) return NULL;

    uint8_t *bytes = (uint8_t *)packed;

    ari_Decoder *dec = ari_alloc(sizeof(ari_Decoder));
    if (!dec) return NULL;

    memcpy(&dec->unpacked_size, bytes + 16, 8);

    dec->low = 0;
    dec->high = MAX_RANGE;
    dec->z = 0;
    dec->data = bytes + 24;
    dec->bit_pos = 0;
    dec->decoded_count = 0;

    for (int i = 0; i < BITS; i++) {
        dec->z = dec->z * 2 + read_bit(dec);
    }

    return dec;
}

int ari_decode_bit(ari_Decoder *dec, float p0) {
    uint64_t range = dec->high - dec->low;
    uint64_t m = dec->low + (uint64_t)(range * p0);
    if (m <= dec->low) m = dec->low + 1;
    if (m >= dec->high) m = dec->high - 1;

    int bit;
    if (dec->z < m) {
        bit = 0;
        dec->high = m;
    } else {
        bit = 1;
        dec->low = m;
    }

    dec->decoded_count++;

    while (1) {
        if (dec->high <= HALF) {
            // pass
        } else if (dec->low >= HALF) {
            dec->low -= HALF;
            dec->high -= HALF;
            dec->z -= HALF;
        } else if (dec->low >= QUARTER && dec->high <= HALF + QUARTER) {
            dec->low -= QUARTER;
            dec->high -= QUARTER;
            dec->z -= QUARTER;
        } else {
            break;
        }
        dec->low <<= 1;
        dec->high <<= 1;
        dec->z = dec->z * 2 + read_bit(dec);
    }

    return bit;
}

void ari_free_decoder(ari_Decoder *dec) {
    if (dec) {
        ari_free(dec);
    }
}
