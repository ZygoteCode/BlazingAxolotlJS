#include <napi.h>
#include <immintrin.h> // AVX2 Intrinsics
#include <vector>
#include <cstring>
#include <cstdint>

#if defined(_MSC_VER)
#define ALIGNED_ALLOC(size, alignment) _aligned_malloc(size, alignment)
#define ALIGNED_FREE(ptr) _aligned_free(ptr)
#else
#include <stdlib.h>
#define ALIGNED_ALLOC(size, alignment) aligned_alloc(alignment, size)
#define ALIGNED_FREE(ptr) free(ptr)
#endif

class BlazingAxolotl : public Napi::ObjectWrap<BlazingAxolotl> {
public:
    static Napi::Object Init(Napi::Env env, Napi::Object exports) {
        Napi::Function func = DefineClass(env, "BlazingAxolotl", {
            InstanceMethod("internalComputeHash", &BlazingAxolotl::InternalComputeHash)
        });
        exports.Set("BlazingAxolotl", func);
        return exports;
    }

    BlazingAxolotl(const Napi::CallbackInfo& info) : Napi::ObjectWrap<BlazingAxolotl>(info) {
        // Allocate 512KB aligned to 32 bytes for AVX2
        memoryMatrix = (uint64_t*)ALIGNED_ALLOC(MemorySizeWords * sizeof(uint64_t), 32);
        std::memset(memoryMatrix, 0, MemorySizeWords * sizeof(uint64_t));
    }

    ~BlazingAxolotl() {
        if (memoryMatrix) {
            std::memset(memoryMatrix, 0, MemorySizeWords * sizeof(uint64_t));
            ALIGNED_FREE(memoryMatrix);
        }
    }

private:
    static const int MemorySizeWords = (512 * 1024) / sizeof(uint64_t);
    static const int MemoryWalkIterations = 8192;
    uint64_t* memoryMatrix;

    // NUMS Constants
    const __m256i K0 = _mm256_set_epi64x(0xe9b5dba58189dbbc, 0xb5c0fbcfec4d3b2f, 0x7137449123ef65cd, 0x428a2f98d728ae22);
    const __m256i K1 = _mm256_set_epi64x(0xab1c5ed5da6d8118, 0x923f82a4af194f9b, 0x59f111f1b605d019, 0x3956c25bf348b538);

    inline __m256i RotateLeft(__m256i val, int count) {
        return _mm256_or_si256(
            _mm256_slli_epi64(val, count),
            _mm256_srli_epi64(val, 64 - count)
        );
    }

    void FluxPermutation(__m256i& v0, __m256i& v1, __m256i& v2, __m256i& v3) {
        v0 = _mm256_add_epi64(v0, v1);
        v2 = _mm256_add_epi64(v2, v3);
        v1 = RotateLeft(v1, 13);
        v3 = RotateLeft(v3, 16);
        v1 = _mm256_xor_si256(v1, v0);
        v3 = _mm256_xor_si256(v3, v2);

        v0 = _mm256_add_epi64(v0, v3);
        v2 = _mm256_add_epi64(v2, v1);
        v3 = RotateLeft(v3, 21);
        v1 = RotateLeft(v1, 17);
        v3 = _mm256_xor_si256(v3, v2);
        v1 = _mm256_xor_si256(v1, v0);

        __m256i temp = v0; v0 = v3; v3 = temp;
    }

    Napi::Value InternalComputeHash(const Napi::CallbackInfo& info) {
        Napi::Env env = info.Env();
        Napi::Buffer<uint8_t> dataBuf = info[0].As<Napi::Buffer<uint8_t>>();
        Napi::Buffer<uint8_t> saltBuf = info[1].As<Napi::Buffer<uint8_t>>();

        __m256i s0 = K0;
        __m256i s1 = K1;
        __m256i s2 = _mm256_setzero_si256();
        __m256i s3 = _mm256_load_si256((__m256i*)saltBuf.Data());

        // Phase 2: Absorption
        size_t length = dataBuf.Length();
        size_t offset = 0;
        uint8_t* pData = dataBuf.Data();

        while (offset < length) {
            __m256i dataBlock;
            if (offset + 32 <= length) {
                dataBlock = _mm256_loadu_si256((__m256i*)(pData + offset));
            } else {
                uint8_t tempBuf[32] = {0};
                size_t remaining = length - offset;
                std::memcpy(tempBuf, pData + offset, remaining);
                tempBuf[remaining] = 0x80;
                dataBlock = _mm256_loadu_si256((__m256i*)tempBuf);
            }
            s2 = _mm256_xor_si256(s2, dataBlock);
            FluxPermutation(s0, s1, s2, s3);
            offset += 32;
        }

        // Phase 3.1: Initialize Memory Matrix (Xorshift128+ optimized)
        uint64_t* ptr = memoryMatrix;
        __m256i ms0 = s0;
        __m256i ms1 = s1;
        for (int i = 0; i < MemorySizeWords / 16; i++) {
            __m256i s1_copy = ms1;
            ms1 = ms0;
            ms0 = s1_copy;
            ms1 = _mm256_xor_si256(ms1, _mm256_slli_epi64(ms1, 23));
            ms1 = _mm256_xor_si256(ms1, _mm256_srli_epi64(ms1, 17));
            ms1 = _mm256_xor_si256(ms1, ms0);
            ms1 = _mm256_xor_si256(ms1, _mm256_srli_epi64(ms0, 26));
            __m256i res1 = _mm256_add_epi64(ms1, ms0);
            ms0 = _mm256_add_epi64(ms0, K0);

            _mm256_store_si256((__m256i*)ptr, res1);
            _mm256_store_si256((__m256i*)(ptr + 4), _mm256_xor_si256(res1, K1));
            _mm256_store_si256((__m256i*)(ptr + 8), _mm256_add_epi64(res1, ms1));
            _mm256_store_si256((__m256i*)(ptr + 12), _mm256_xor_si256(ms0, res1));
            ptr += 16;
        }

        // Phase 3.2: Memory Walk (Latency Bound)
        uint64_t mask = MemorySizeWords - 1;
        uint64_t idx = ((uint64_t*)&s0)[0] & mask;
        uint64_t prevValue = ((uint64_t*)&s1)[0];

        for (int i = 0; i < MemoryWalkIterations; i++) {
            uint64_t memVal = memoryMatrix[idx];
            __m256i noise = _mm256_set1_epi64x(memVal);
            s0 = _mm256_xor_si256(s0, noise);
            s2 = _mm256_add_epi64(s2, noise);

            prevValue = (memVal * 0x9E3779B97F4A7C15) ^ (prevValue >> 12);
            memoryMatrix[idx] = ((uint64_t*)&s0)[1] ^ prevValue;
            idx = (idx ^ prevValue ^ (((uint64_t*)&s3)[0] >> 3)) & mask;

            if ((i & 63) == 0) FluxPermutation(s0, s1, s2, s3);
        }

        // Phase 4: Finalization
        for (int i = 0; i < 10; i++) {
            FluxPermutation(s0, s1, s2, s3);
            s0 = _mm256_add_epi64(s0, _mm256_set1_epi64x((uint64_t)length));
        }

        __m256i finalState = _mm256_xor_si256(_mm256_xor_si256(s0, s1), _mm256_xor_si256(s2, s3));
        Napi::Buffer<uint8_t> output = Napi::Buffer<uint8_t>::New(env, 32);
        _mm256_storeu_si256((__m256i*)output.Data(), finalState);

        return output;
    }
};

Napi::Object InitAll(Napi::Env env, Napi::Object exports) {
    return BlazingAxolotl::Init(env, exports);
}

NODE_API_MODULE(blazing_axolotl_native, InitAll)