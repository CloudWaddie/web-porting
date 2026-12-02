#include <stdint.h>
#include <string.h>

static int lz4_decompress_block(const uint8_t* src, uint8_t* dst, int srcSize, int dstCapacity) {
    const uint8_t* ip = src;
    const uint8_t* iend = src + srcSize;
    uint8_t* op = dst;
    uint8_t* oend = dst + dstCapacity;

    while (ip < iend) {
        uint8_t token = *ip++;
        int litLen = token >> 4;
        if (litLen == 15) {
            uint8_t s;
            do {
                if (ip >= iend) return -1;
                s = *ip++;
                litLen += s;
            } while (s == 255);
        }
        if (ip + litLen > iend || op + litLen > oend) return -1;
        memcpy(op, ip, (size_t)litLen);
        ip += litLen;
        op += litLen;
        if (ip >= iend) break;

        if (ip + 2 > iend) return -1;
        uint16_t offset = (uint16_t)(ip[0] | (ip[1] << 8));
        ip += 2;
        if (offset == 0 || op - dst < offset) return -1;

        int matchLen = (token & 0x0F) + 4;
        if ((token & 0x0F) == 15) {
            uint8_t s;
            do {
                if (ip >= iend) return -1;
                s = *ip++;
                matchLen += s;
            } while (s == 255);
        }
        if (op + matchLen > oend) return -1;
        const uint8_t* match = op - offset;
        for (int i = 0; i < matchLen; i++) {
            op[i] = match[i];
        }
        op += matchLen;
    }
    return (int)(op - dst);
}

static int lz4_compress_store(const uint8_t* src, uint8_t* dst, int srcSize, int dstCapacity) {
    if (srcSize <= 0) return 0;
    int extra = srcSize >= 15 ? ((srcSize - 15) / 255 + 1) : 0;
    int needed = 1 + extra + srcSize;
    if (needed > dstCapacity) return 0;
    uint8_t* op = dst;
    if (srcSize < 15) {
        *op++ = (uint8_t)(srcSize << 4);
    } else {
        *op++ = 0xF0;
        int rem = srcSize - 15;
        while (rem >= 255) { *op++ = 255; rem -= 255; }
        *op++ = (uint8_t)rem;
    }
    memcpy(op, src, (size_t)srcSize);
    op += srcSize;
    return (int)(op - dst);
}

int Java_org_lwjgl_util_lz4_LZ4_LZ4_1compressBound(void* env, void* clazz, int inputSize) {
    (void)env; (void)clazz;
    return inputSize + (inputSize / 255) + 16;
}

int Java_org_lwjgl_util_lz4_LZ4_nLZ4_1compress_1default(void* env, void* clazz, const uint8_t* src, uint8_t* dst, int srcSize, int dstCapacity) {
    (void)env; (void)clazz;
    return lz4_compress_store(src, dst, srcSize, dstCapacity);
}

int Java_org_lwjgl_util_lz4_LZ4_nLZ4_1decompress_1safe(void* env, void* clazz, const uint8_t* src, uint8_t* dst, int compressedSize, int dstCapacity) {
    (void)env; (void)clazz;
    return lz4_decompress_block(src, dst, compressedSize, dstCapacity);
}
