#include "ari.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

int main() {
    srand(time(NULL));

    float p0_table[4] = {0.1, 0.2, 0.8, 0.9};
    int n = 8000000;

    unsigned char *original = malloc((n + 7)/8);
    if (!original) {
        fprintf(stderr, "Failed to allocate original array\n");
        return 1;
    }
    memset(original, 0, (n + 7)/8);

    int context = 0;
    for (int i = 0; i < n; i++) {
        float p0 = p0_table[context];
        int bit = ((float)rand() / RAND_MAX) < p0 ? 0 : 1;
        original[i>>3] |= bit << (i&7);
        context = ((context << 1) | bit) & 3;
    }

    ari_Encoder *enc = ari_new_encoder();
    if (!enc) {
        fprintf(stderr, "Failed to create encoder\n");
        free(original);
        return 1;
    }

    context = 0;
    for (int i = 0; i < n; i++) {
        float p0 = p0_table[context];
        int bit = (original[i>>3] >> (i&7))&1;
        if (ari_encode(enc, bit, p0) < 0) {
            fprintf(stderr, "Encoding failed at position %d\n", i);
            free(original);
            return 1;
        }
        context = ((context << 1) | bit) & 3;
    }

    void *packed = ari_get_packed(enc);
    if (!packed) {
        fprintf(stderr, "Failed to get packed data\n");
        ari_free_encoder(enc);
        free(original);
        return 1;
    }

    unsigned long long packed_size;
    memcpy(&packed_size, packed, 8);

    printf("Original bits: %d (%d bytes)\n", n, (n+7)/8);
    printf("Packed size: %llu bytes\n", packed_size);
    printf("Compression ratio: %.2f%%\n", 100.0 * packed_size * 8 / n);

    ari_free_encoder(enc);

    ari_Decoder *dec = ari_new_decoder(packed);
    if (!dec) {
        fprintf(stderr, "Failed to create decoder\n");
        ari_free(packed);
        free(original);
        return 1;
    }

    int mismatch = 0;
    context = 0;
    for (int i = 0; i < n; i++) {
        float p0 = p0_table[context];
        int decoded = ari_decode_bit(dec, p0);
        int bit = (original[i>>3]>>(i&7))&1;
        if (decoded != bit) {
            if (mismatch == 0) {
                fprintf(stderr, "Mismatch at position %d: expected %d, got %d\n",
                        i, bit, decoded);
            }
            mismatch++;
        }
        context = ((context << 1) | decoded) & 3;
    }

    ari_free_decoder(dec);
    ari_free(packed);
    free(original);

    if (mismatch == 0) {
        printf("SUCCESS: All bits decoded correctly!\n");
        return 0;
    } else {
        fprintf(stderr, "FAILURE: %d mismatches found\n", mismatch);
        return 1;
    }
}
