/*
 * mve_emu.h - plain C stand-ins for the Helium intrinsics used in this project
 *
 * Only for the host tests. A PC has no Helium, so the vector kernels could
 * not run there at all. With these functions the very same kernel source
 * compiles on the host and its logic (loop bounds, tails, widths) is tested.
 * What this cannot prove is that the real instructions behave like these
 * models. That is the job of vis_selftest() and nn_selftest() on the chip.
 *
 * Enabled with -DHOST_MVE_EMULATION (see host/Makefile).
 *
 * A predicate (mve_pred16_t) has one bit per byte of the vector: 1 bit per
 * 8 bit lane, 2 bits per 16 bit lane, 4 bits per 32 bit lane.
 */
#ifndef UTIL_MVE_EMU_H
#define UTIL_MVE_EMU_H

#include <stdint.h>

typedef struct { uint8_t v[16]; } uint8x16_t;
typedef struct { int8_t v[16]; }  int8x16_t;
typedef struct { uint16_t v[8]; } uint16x8_t;
typedef struct { int16_t v[8]; }  int16x8_t;
typedef struct { int32_t v[4]; }  int32x4_t;
typedef uint16_t mve_pred16_t;

#define MVE_EMU_INLINE    static inline __attribute__((unused))

/* --- predicates ------------------------------------------------------------------------------------------- */

MVE_EMU_INLINE mve_pred16_t vctp8q (uint32_t n)
{
    return (mve_pred16_t) ((n >= 16U) ? 0xFFFFU : ((1U << n) - 1U));
}

MVE_EMU_INLINE mve_pred16_t vctp16q (uint32_t n)
{
    return (mve_pred16_t) ((n >= 8U) ? 0xFFFFU : ((1U << (2U * n)) - 1U));
}

/* --- 8 bit lanes -------------------------------------------------------------------------------------------- */

MVE_EMU_INLINE uint8x16_t vdupq_n_u8 (uint8_t a)
{
    uint8x16_t r;

    for (int i = 0; i < 16; i++)
    {
        r.v[i] = a;
    }

    return r;
}

MVE_EMU_INLINE uint8x16_t vld1q_u8 (const uint8_t * p)
{
    uint8x16_t r;

    for (int i = 0; i < 16; i++)
    {
        r.v[i] = p[i];
    }

    return r;
}

/* Lanes whose predicate bit is clear are not read and become zero. */
MVE_EMU_INLINE uint8x16_t vld1q_z_u8 (const uint8_t * p, mve_pred16_t pred)
{
    uint8x16_t r;

    for (int i = 0; i < 16; i++)
    {
        r.v[i] = (0U != (pred & (1U << i))) ? p[i] : 0U;
    }

    return r;
}

MVE_EMU_INLINE void vst1q_u8 (uint8_t * p, uint8x16_t a)
{
    for (int i = 0; i < 16; i++)
    {
        p[i] = a.v[i];
    }
}

/* Lanes whose predicate bit is clear are not written. */
MVE_EMU_INLINE void vst1q_p_u8 (uint8_t * p, uint8x16_t a, mve_pred16_t pred)
{
    for (int i = 0; i < 16; i++)
    {
        if (0U != (pred & (1U << i)))
        {
            p[i] = a.v[i];
        }
    }
}

MVE_EMU_INLINE uint8x16_t vabdq_u8 (uint8x16_t a, uint8x16_t b)
{
    uint8x16_t r;

    for (int i = 0; i < 16; i++)
    {
        r.v[i] = (uint8_t) ((a.v[i] > b.v[i]) ? (a.v[i] - b.v[i]) : (b.v[i] - a.v[i]));
    }

    return r;
}

/* "_x": inactive lanes hold an unspecified value. The model returns zero there. */
MVE_EMU_INLINE uint8x16_t vabdq_x_u8 (uint8x16_t a, uint8x16_t b, mve_pred16_t pred)
{
    uint8x16_t r = vabdq_u8(a, b);

    for (int i = 0; i < 16; i++)
    {
        if (0U == (pred & (1U << i)))
        {
            r.v[i] = 0U;
        }
    }

    return r;
}

/* Unsigned "higher than" against a scalar. */
MVE_EMU_INLINE mve_pred16_t vcmphiq_n_u8 (uint8x16_t a, uint8_t b)
{
    unsigned r = 0U;

    for (int i = 0; i < 16; i++)
    {
        if (a.v[i] > b)
        {
            r |= 1U << i;
        }
    }

    return (mve_pred16_t) r;
}

/* "_m" compare: lanes that are inactive in pred give false. */
MVE_EMU_INLINE mve_pred16_t vcmphiq_m_n_u8 (uint8x16_t a, uint8_t b, mve_pred16_t pred)
{
    return (mve_pred16_t) (vcmphiq_n_u8(a, b) & pred);
}

/* a where the predicate is set, b elsewhere. */
MVE_EMU_INLINE uint8x16_t vpselq_u8 (uint8x16_t a, uint8x16_t b, mve_pred16_t pred)
{
    uint8x16_t r;

    for (int i = 0; i < 16; i++)
    {
        r.v[i] = (0U != (pred & (1U << i))) ? a.v[i] : b.v[i];
    }

    return r;
}

/* acc + sum of all lanes. */
MVE_EMU_INLINE uint32_t vaddvaq_u8 (uint32_t acc, uint8x16_t a)
{
    for (int i = 0; i < 16; i++)
    {
        acc += a.v[i];
    }

    return acc;
}

MVE_EMU_INLINE uint32_t vaddvaq_p_u8 (uint32_t acc, uint8x16_t a, mve_pred16_t pred)
{
    for (int i = 0; i < 16; i++)
    {
        if (0U != (pred & (1U << i)))
        {
            acc += a.v[i];
        }
    }

    return acc;
}

/* --- 16 bit lanes ------------------------------------------------------------------------------------------- */

MVE_EMU_INLINE uint16x8_t vdupq_n_u16 (uint16_t a)
{
    uint16x8_t r;

    for (int i = 0; i < 8; i++)
    {
        r.v[i] = a;
    }

    return r;
}

MVE_EMU_INLINE int16x8_t vdupq_n_s16 (int16_t a)
{
    int16x8_t r;

    for (int i = 0; i < 8; i++)
    {
        r.v[i] = a;
    }

    return r;
}

/* Loads 8 bytes and widens each to 16 bits (zero extension). */
MVE_EMU_INLINE uint16x8_t vldrbq_u16 (const uint8_t * p)
{
    uint16x8_t r;

    for (int i = 0; i < 8; i++)
    {
        r.v[i] = p[i];
    }

    return r;
}

/* Loads 8 bytes and widens each to 16 bits (sign extension). */
MVE_EMU_INLINE int16x8_t vldrbq_s16 (const int8_t * p)
{
    int16x8_t r;

    for (int i = 0; i < 8; i++)
    {
        r.v[i] = p[i];
    }

    return r;
}

MVE_EMU_INLINE int16x8_t vldrbq_z_s16 (const int8_t * p, mve_pred16_t pred)
{
    int16x8_t r;

    for (int i = 0; i < 8; i++)
    {
        r.v[i] = (0U != (pred & (1U << (2 * i)))) ? (int16_t) p[i] : (int16_t) 0;
    }

    return r;
}

/* Stores the low byte of each 16 bit lane. */
MVE_EMU_INLINE void vstrbq_u16 (uint8_t * p, uint16x8_t a)
{
    for (int i = 0; i < 8; i++)
    {
        p[i] = (uint8_t) a.v[i];
    }
}

MVE_EMU_INLINE uint16x8_t vaddq_u16 (uint16x8_t a, uint16x8_t b)
{
    uint16x8_t r;

    for (int i = 0; i < 8; i++)
    {
        r.v[i] = (uint16_t) (a.v[i] + b.v[i]);
    }

    return r;
}

MVE_EMU_INLINE int16x8_t vaddq_s16 (int16x8_t a, int16x8_t b)
{
    int16x8_t r;

    for (int i = 0; i < 8; i++)
    {
        r.v[i] = (int16_t) (a.v[i] + b.v[i]);
    }

    return r;
}

MVE_EMU_INLINE int16x8_t vaddq_n_s16 (int16x8_t a, int16_t b)
{
    int16x8_t r;

    for (int i = 0; i < 8; i++)
    {
        r.v[i] = (int16_t) (a.v[i] + b);
    }

    return r;
}

MVE_EMU_INLINE int16x8_t vsubq_s16 (int16x8_t a, int16x8_t b)
{
    int16x8_t r;

    for (int i = 0; i < 8; i++)
    {
        r.v[i] = (int16_t) (a.v[i] - b.v[i]);
    }

    return r;
}

MVE_EMU_INLINE uint16x8_t vshlq_n_u16 (uint16x8_t a, int n)
{
    uint16x8_t r;

    for (int i = 0; i < 8; i++)
    {
        r.v[i] = (uint16_t) (a.v[i] << n);
    }

    return r;
}

MVE_EMU_INLINE int16x8_t vabsq_s16 (int16x8_t a)
{
    int16x8_t r;

    for (int i = 0; i < 8; i++)
    {
        r.v[i] = (int16_t) ((a.v[i] < 0) ? -a.v[i] : a.v[i]);
    }

    return r;
}

MVE_EMU_INLINE uint16x8_t vminq_u16 (uint16x8_t a, uint16x8_t b)
{
    uint16x8_t r;

    for (int i = 0; i < 8; i++)
    {
        r.v[i] = (a.v[i] < b.v[i]) ? a.v[i] : b.v[i];
    }

    return r;
}

MVE_EMU_INLINE int16x8_t vreinterpretq_s16_u16 (uint16x8_t a)
{
    int16x8_t r;

    for (int i = 0; i < 8; i++)
    {
        r.v[i] = (int16_t) a.v[i];
    }

    return r;
}

MVE_EMU_INLINE uint16x8_t vreinterpretq_u16_s16 (int16x8_t a)
{
    uint16x8_t r;

    for (int i = 0; i < 8; i++)
    {
        r.v[i] = (uint16_t) a.v[i];
    }

    return r;
}

/* acc + sum of a[i] * b[i] over all lanes, in 32 bit arithmetic. */
MVE_EMU_INLINE int32_t vmladavaq_s16 (int32_t acc, int16x8_t a, int16x8_t b)
{
    for (int i = 0; i < 8; i++)
    {
        acc += (int32_t) a.v[i] * (int32_t) b.v[i];
    }

    return acc;
}

MVE_EMU_INLINE int32_t vmladavaq_p_s16 (int32_t acc, int16x8_t a, int16x8_t b, mve_pred16_t pred)
{
    for (int i = 0; i < 8; i++)
    {
        if (0U != (pred & (1U << (2 * i))))
        {
            acc += (int32_t) a.v[i] * (int32_t) b.v[i];
        }
    }

    return acc;
}

/* --- 8 bit signed lanes (neural network kernels) ----------------------------------------------------------- */

MVE_EMU_INLINE int8x16_t vldrbq_z_s8 (const int8_t * p, mve_pred16_t pred)
{
    int8x16_t r;

    for (int i = 0; i < 16; i++)
    {
        r.v[i] = (0U != (pred & (1U << i))) ? p[i] : (int8_t) 0;
    }

    return r;
}

/* acc + sum of a[i] * b[i] over all 16 lanes, in 32 bit arithmetic. */
MVE_EMU_INLINE int32_t vmladavaq_s8 (int32_t acc, int8x16_t a, int8x16_t b)
{
    for (int i = 0; i < 16; i++)
    {
        acc += (int32_t) a.v[i] * (int32_t) b.v[i];
    }

    return acc;
}

/* --- 32 bit lanes ------------------------------------------------------------------------------------------ */

MVE_EMU_INLINE int32x4_t vdupq_n_s32 (int32_t a)
{
    int32x4_t r;

    for (int i = 0; i < 4; i++)
    {
        r.v[i] = a;
    }

    return r;
}

MVE_EMU_INLINE int32x4_t vld1q_s32 (const int32_t * p)
{
    int32x4_t r;

    for (int i = 0; i < 4; i++)
    {
        r.v[i] = p[i];
    }

    return r;
}

/* Loads 4 bytes and widens each to 32 bits (sign extension). */
MVE_EMU_INLINE int32x4_t vldrbq_s32 (const int8_t * p)
{
    int32x4_t r;

    for (int i = 0; i < 4; i++)
    {
        r.v[i] = p[i];
    }

    return r;
}

/* Stores the low byte of each 32 bit lane. */
MVE_EMU_INLINE void vstrbq_s32 (int8_t * p, int32x4_t a)
{
    for (int i = 0; i < 4; i++)
    {
        p[i] = (int8_t) (uint8_t) ((uint32_t) a.v[i] & 0xFFU);
    }
}

MVE_EMU_INLINE int32x4_t vaddq_s32 (int32x4_t a, int32x4_t b)
{
    int32x4_t r;

    for (int i = 0; i < 4; i++)
    {
        r.v[i] = (int32_t) ((uint32_t) a.v[i] + (uint32_t) b.v[i]);
    }

    return r;
}

MVE_EMU_INLINE int32x4_t vaddq_n_s32 (int32x4_t a, int32_t b)
{
    return vaddq_s32(a, vdupq_n_s32(b));
}

MVE_EMU_INLINE int32x4_t vmulq_s32 (int32x4_t a, int32x4_t b)
{
    int32x4_t r;

    for (int i = 0; i < 4; i++)
    {
        r.v[i] = (int32_t) ((uint32_t) a.v[i] * (uint32_t) b.v[i]);
    }

    return r;
}

MVE_EMU_INLINE int32x4_t vmaxq_s32 (int32x4_t a, int32x4_t b)
{
    int32x4_t r;

    for (int i = 0; i < 4; i++)
    {
        r.v[i] = (a.v[i] > b.v[i]) ? a.v[i] : b.v[i];
    }

    return r;
}

MVE_EMU_INLINE int32x4_t vminq_s32 (int32x4_t a, int32x4_t b)
{
    int32x4_t r;

    for (int i = 0; i < 4; i++)
    {
        r.v[i] = (a.v[i] < b.v[i]) ? a.v[i] : b.v[i];
    }

    return r;
}

MVE_EMU_INLINE int32x4_t vandq_s32 (int32x4_t a, int32x4_t b)
{
    int32x4_t r;

    for (int i = 0; i < 4; i++)
    {
        r.v[i] = a.v[i] & b.v[i];
    }

    return r;
}

/* Saturating add. */
MVE_EMU_INLINE int32x4_t vqaddq_s32 (int32x4_t a, int32x4_t b)
{
    int32x4_t r;

    for (int i = 0; i < 4; i++)
    {
        int64_t sum = (int64_t) a.v[i] + (int64_t) b.v[i];

        r.v[i] = (sum > INT32_MAX) ? INT32_MAX : ((sum < INT32_MIN) ? INT32_MIN : (int32_t) sum);
    }

    return r;
}

/* Arithmetic shift right by a constant 1..32. */
MVE_EMU_INLINE int32x4_t vshrq_n_s32 (int32x4_t a, int n)
{
    int32x4_t r;

    for (int i = 0; i < 4; i++)
    {
        r.v[i] = (int32_t) ((int64_t) a.v[i] >> n);
    }

    return r;
}

/* Shift by a signed per lane count taken from the low byte of b: positive = left, negative = right
 * (arithmetic, no rounding). */
MVE_EMU_INLINE int32x4_t vshlq_s32 (int32x4_t a, int32x4_t b)
{
    int32x4_t r;

    for (int i = 0; i < 4; i++)
    {
        int count = (int8_t) (uint8_t) ((uint32_t) b.v[i] & 0xFFU);

        if (count >= 32)
        {
            r.v[i] = 0;
        }
        else if (count >= 0)
        {
            r.v[i] = (int32_t) ((uint32_t) a.v[i] << count);
        }
        else
        {
            r.v[i] = (int32_t) ((int64_t) a.v[i] >> ((count < -32) ? 32 : -count));
        }
    }

    return r;
}

/* Like vshlq_s32, but a right shift rounds: half of the last dropped bit is added first. */
MVE_EMU_INLINE int32x4_t vrshlq_s32 (int32x4_t a, int32x4_t b)
{
    int32x4_t r;

    for (int i = 0; i < 4; i++)
    {
        int count = (int8_t) (uint8_t) ((uint32_t) b.v[i] & 0xFFU);

        if (count >= 32)
        {
            r.v[i] = 0;
        }
        else if (count >= 0)
        {
            r.v[i] = (int32_t) ((uint32_t) a.v[i] << count);
        }
        else
        {
            int n = (count < -33) ? 33 : -count;

            r.v[i] = (int32_t) (((int64_t) a.v[i] + ((int64_t) 1 << (n - 1))) >> n);
        }
    }

    return r;
}

/* Saturating rounding doubling multiply, high half: sat((2 * a * b + 2^31) >> 32). */
MVE_EMU_INLINE int32x4_t vqrdmulhq_s32 (int32x4_t a, int32x4_t b)
{
    int32x4_t r;

    for (int i = 0; i < 4; i++)
    {
        int64_t high = (((int64_t) a.v[i] * (int64_t) b.v[i]) + ((int64_t) 1 << 30)) >> 31;

        r.v[i] = (high > INT32_MAX) ? INT32_MAX : (int32_t) high;
    }

    return r;
}

#endif
