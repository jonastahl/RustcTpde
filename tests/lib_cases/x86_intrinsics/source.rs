// x86 intrinsics from `std::arch` that end up in `codegen_llvm_intrinsic_call`.
// Vectors cross the ABI as plain arrays and are transmuted inside, so the test
// does not depend on how `__m128` & co. are passed. Functions that need more
// than SSE2 carry a `target_feature`, the test only calls them if the CPU has it.

use std::arch::x86_64::*;
use std::mem::transmute;

type B16 = [u8; 16];
type W8 = [i16; 8];
type D4 = [i32; 4];
type Q2 = [u64; 2];
type F4 = [f32; 4];
type F2 = [f64; 2];

// ---- misc ----

#[no_mangle]
fn pause() {
    _mm_pause()
}

#[no_mangle]
fn rdtsc() -> u64 {
    unsafe { _rdtsc() }
}

#[no_mangle]
fn rdtscp() -> (u64, u32) {
    let mut aux = 0;
    let tsc = unsafe { __rdtscp(&mut aux) };
    (tsc, aux)
}

#[no_mangle]
#[target_feature(enable = "xsave")]
unsafe fn xgetbv0() -> u64 {
    _xgetbv(0)
}

// ---- add with carry / sub with borrow ----

#[no_mangle]
fn addcarry_u32(c: u8, a: u32, b: u32) -> (u8, u32) {
    let mut out = 0;
    let c = _addcarry_u32(c, a, b, &mut out);
    (c, out)
}

#[no_mangle]
fn addcarry_u64(c: u8, a: u64, b: u64) -> (u8, u64) {
    let mut out = 0;
    let c = _addcarry_u64(c, a, b, &mut out);
    (c, out)
}

#[no_mangle]
fn subborrow_u32(c: u8, a: u32, b: u32) -> (u8, u32) {
    let mut out = 0;
    let c = _subborrow_u32(c, a, b, &mut out);
    (c, out)
}

#[no_mangle]
fn subborrow_u64(c: u8, a: u64, b: u64) -> (u8, u64) {
    let mut out = 0;
    let c = _subborrow_u64(c, a, b, &mut out);
    (c, out)
}

// 256 bit addition as a carry chain.
#[no_mangle]
fn add_u256(a: [u64; 4], b: [u64; 4]) -> ([u64; 4], u8) {
    let mut r = [0u64; 4];
    let mut c = 0;
    for i in 0..4 {
        c = _addcarry_u64(c, a[i], b[i], &mut r[i]);
    }
    (r, c)
}

// ---- SSE2 integer ----

#[no_mangle]
fn sad_epu8(a: B16, b: B16) -> Q2 {
    unsafe { transmute(_mm_sad_epu8(transmute(a), transmute(b))) }
}

#[no_mangle]
fn madd_epi16(a: W8, b: W8) -> D4 {
    unsafe { transmute(_mm_madd_epi16(transmute(a), transmute(b))) }
}

#[no_mangle]
fn sll_epi16(a: W8, n: Q2) -> W8 {
    unsafe { transmute(_mm_sll_epi16(transmute(a), transmute(n))) }
}

#[no_mangle]
fn sll_epi32(a: D4, n: Q2) -> D4 {
    unsafe { transmute(_mm_sll_epi32(transmute(a), transmute(n))) }
}

#[no_mangle]
fn sll_epi64(a: Q2, n: Q2) -> Q2 {
    unsafe { transmute(_mm_sll_epi64(transmute(a), transmute(n))) }
}

#[no_mangle]
fn srl_epi16(a: W8, n: Q2) -> W8 {
    unsafe { transmute(_mm_srl_epi16(transmute(a), transmute(n))) }
}

#[no_mangle]
fn srl_epi32(a: D4, n: Q2) -> D4 {
    unsafe { transmute(_mm_srl_epi32(transmute(a), transmute(n))) }
}

#[no_mangle]
fn srl_epi64(a: Q2, n: Q2) -> Q2 {
    unsafe { transmute(_mm_srl_epi64(transmute(a), transmute(n))) }
}

#[no_mangle]
fn sra_epi16(a: W8, n: Q2) -> W8 {
    unsafe { transmute(_mm_sra_epi16(transmute(a), transmute(n))) }
}

#[no_mangle]
fn sra_epi32(a: D4, n: Q2) -> D4 {
    unsafe { transmute(_mm_sra_epi32(transmute(a), transmute(n))) }
}

// ---- SSE / SSE2 float ----

#[no_mangle]
fn min_ps(a: F4, b: F4) -> F4 {
    unsafe { transmute(_mm_min_ps(transmute(a), transmute(b))) }
}

#[no_mangle]
fn max_ps(a: F4, b: F4) -> F4 {
    unsafe { transmute(_mm_max_ps(transmute(a), transmute(b))) }
}

#[no_mangle]
fn min_pd(a: F2, b: F2) -> F2 {
    unsafe { transmute(_mm_min_pd(transmute(a), transmute(b))) }
}

#[no_mangle]
fn max_pd(a: F2, b: F2) -> F2 {
    unsafe { transmute(_mm_max_pd(transmute(a), transmute(b))) }
}

#[no_mangle]
fn min_ss(a: F4, b: F4) -> F4 {
    unsafe { transmute(_mm_min_ss(transmute(a), transmute(b))) }
}

#[no_mangle]
fn max_ss(a: F4, b: F4) -> F4 {
    unsafe { transmute(_mm_max_ss(transmute(a), transmute(b))) }
}

#[no_mangle]
fn min_sd(a: F2, b: F2) -> F2 {
    unsafe { transmute(_mm_min_sd(transmute(a), transmute(b))) }
}

#[no_mangle]
fn max_sd(a: F2, b: F2) -> F2 {
    unsafe { transmute(_mm_max_sd(transmute(a), transmute(b))) }
}

#[no_mangle]
fn rcp_ps(a: F4) -> F4 {
    unsafe { transmute(_mm_rcp_ps(transmute(a))) }
}

#[no_mangle]
fn rsqrt_ps(a: F4) -> F4 {
    unsafe { transmute(_mm_rsqrt_ps(transmute(a))) }
}

#[no_mangle]
fn rcp_ss(a: F4) -> F4 {
    unsafe { transmute(_mm_rcp_ss(transmute(a))) }
}

#[no_mangle]
fn rsqrt_ss(a: F4) -> F4 {
    unsafe { transmute(_mm_rsqrt_ss(transmute(a))) }
}

#[no_mangle]
fn cmpeq_ps(a: F4, b: F4) -> D4 {
    unsafe { transmute(_mm_cmpeq_ps(transmute(a), transmute(b))) }
}

#[no_mangle]
fn cmplt_ps(a: F4, b: F4) -> D4 {
    unsafe { transmute(_mm_cmplt_ps(transmute(a), transmute(b))) }
}

#[no_mangle]
fn cmpunord_ps(a: F4, b: F4) -> D4 {
    unsafe { transmute(_mm_cmpunord_ps(transmute(a), transmute(b))) }
}

#[no_mangle]
fn cmpnle_ps(a: F4, b: F4) -> D4 {
    unsafe { transmute(_mm_cmpnle_ps(transmute(a), transmute(b))) }
}

#[no_mangle]
fn cmpneq_pd(a: F2, b: F2) -> Q2 {
    unsafe { transmute(_mm_cmpneq_pd(transmute(a), transmute(b))) }
}

#[no_mangle]
fn cmpord_pd(a: F2, b: F2) -> Q2 {
    unsafe { transmute(_mm_cmpord_pd(transmute(a), transmute(b))) }
}

#[no_mangle]
fn cmple_ss(a: F4, b: F4) -> D4 {
    unsafe { transmute(_mm_cmple_ss(transmute(a), transmute(b))) }
}

#[no_mangle]
fn cmplt_sd(a: F2, b: F2) -> Q2 {
    unsafe { transmute(_mm_cmplt_sd(transmute(a), transmute(b))) }
}

#[no_mangle]
fn cvtps_epi32(a: F4) -> D4 {
    unsafe { transmute(_mm_cvtps_epi32(transmute(a))) }
}

#[no_mangle]
fn cvttps_epi32(a: F4) -> D4 {
    unsafe { transmute(_mm_cvttps_epi32(transmute(a))) }
}

// ---- SSE3 ----

#[no_mangle]
#[target_feature(enable = "sse3")]
unsafe fn lddqu(p: *const u8) -> B16 {
    transmute(_mm_lddqu_si128(p as *const __m128i))
}

// ---- SSSE3 ----

#[no_mangle]
#[target_feature(enable = "ssse3")]
unsafe fn shuffle_epi8(a: B16, b: B16) -> B16 {
    transmute(_mm_shuffle_epi8(transmute(a), transmute(b)))
}

#[no_mangle]
#[target_feature(enable = "ssse3")]
unsafe fn maddubs_epi16(a: B16, b: B16) -> W8 {
    transmute(_mm_maddubs_epi16(transmute(a), transmute(b)))
}

#[no_mangle]
#[target_feature(enable = "ssse3")]
unsafe fn mulhrs_epi16(a: W8, b: W8) -> W8 {
    transmute(_mm_mulhrs_epi16(transmute(a), transmute(b)))
}

// ---- SSE4.2 ----

#[no_mangle]
#[target_feature(enable = "sse4.2")]
unsafe fn crc32_u8(c: u32, v: u8) -> u32 {
    _mm_crc32_u8(c, v)
}

#[no_mangle]
#[target_feature(enable = "sse4.2")]
unsafe fn crc32_u16(c: u32, v: u16) -> u32 {
    _mm_crc32_u16(c, v)
}

#[no_mangle]
#[target_feature(enable = "sse4.2")]
unsafe fn crc32_u32(c: u32, v: u32) -> u32 {
    _mm_crc32_u32(c, v)
}

#[no_mangle]
#[target_feature(enable = "sse4.2")]
unsafe fn crc32_u64(c: u64, v: u64) -> u64 {
    _mm_crc32_u64(c, v)
}

#[no_mangle]
#[target_feature(enable = "sse4.2")]
unsafe fn crc32_bytes(data: &[u8]) -> u32 {
    let mut c = !0u32;
    for &b in data {
        c = _mm_crc32_u8(c, b);
    }
    !c
}

// ---- PCLMULQDQ ----

#[no_mangle]
#[target_feature(enable = "pclmulqdq")]
unsafe fn clmul_00(a: Q2, b: Q2) -> Q2 {
    transmute(_mm_clmulepi64_si128::<0x00>(transmute(a), transmute(b)))
}

#[no_mangle]
#[target_feature(enable = "pclmulqdq")]
unsafe fn clmul_01(a: Q2, b: Q2) -> Q2 {
    transmute(_mm_clmulepi64_si128::<0x01>(transmute(a), transmute(b)))
}

#[no_mangle]
#[target_feature(enable = "pclmulqdq")]
unsafe fn clmul_10(a: Q2, b: Q2) -> Q2 {
    transmute(_mm_clmulepi64_si128::<0x10>(transmute(a), transmute(b)))
}

#[no_mangle]
#[target_feature(enable = "pclmulqdq")]
unsafe fn clmul_11(a: Q2, b: Q2) -> Q2 {
    transmute(_mm_clmulepi64_si128::<0x11>(transmute(a), transmute(b)))
}

// ---- SHA ----

#[no_mangle]
#[target_feature(enable = "sha")]
unsafe fn sha1msg1(a: D4, b: D4) -> D4 {
    transmute(_mm_sha1msg1_epu32(transmute(a), transmute(b)))
}

#[no_mangle]
#[target_feature(enable = "sha")]
unsafe fn sha1msg2(a: D4, b: D4) -> D4 {
    transmute(_mm_sha1msg2_epu32(transmute(a), transmute(b)))
}

#[no_mangle]
#[target_feature(enable = "sha")]
unsafe fn sha1nexte(a: D4, b: D4) -> D4 {
    transmute(_mm_sha1nexte_epu32(transmute(a), transmute(b)))
}

#[no_mangle]
#[target_feature(enable = "sha")]
unsafe fn sha1rnds4_0(a: D4, b: D4) -> D4 {
    transmute(_mm_sha1rnds4_epu32::<0>(transmute(a), transmute(b)))
}

#[no_mangle]
#[target_feature(enable = "sha")]
unsafe fn sha1rnds4_3(a: D4, b: D4) -> D4 {
    transmute(_mm_sha1rnds4_epu32::<3>(transmute(a), transmute(b)))
}

#[no_mangle]
#[target_feature(enable = "sha")]
unsafe fn sha256msg1(a: D4, b: D4) -> D4 {
    transmute(_mm_sha256msg1_epu32(transmute(a), transmute(b)))
}

#[no_mangle]
#[target_feature(enable = "sha")]
unsafe fn sha256msg2(a: D4, b: D4) -> D4 {
    transmute(_mm_sha256msg2_epu32(transmute(a), transmute(b)))
}

#[no_mangle]
#[target_feature(enable = "sha")]
unsafe fn sha256rnds2(a: D4, b: D4, k: D4) -> D4 {
    transmute(_mm_sha256rnds2_epu32(transmute(a), transmute(b), transmute(k)))
}

// ---- F16C ----

#[no_mangle]
#[target_feature(enable = "f16c")]
unsafe fn cvtps_ph_nearest(a: F4) -> W8 {
    transmute(_mm_cvtps_ph::<{ _MM_FROUND_TO_NEAREST_INT }>(transmute(a)))
}

#[no_mangle]
#[target_feature(enable = "f16c")]
unsafe fn cvtps_ph_zero(a: F4) -> W8 {
    transmute(_mm_cvtps_ph::<{ _MM_FROUND_TO_ZERO }>(transmute(a)))
}

#[no_mangle]
#[target_feature(enable = "f16c")]
unsafe fn cvtps_ph_256(a: [f32; 8]) -> W8 {
    transmute(_mm256_cvtps_ph::<{ _MM_FROUND_TO_NEAREST_INT }>(transmute(a)))
}

// ---- AVX / AVX2 ----

#[no_mangle]
#[target_feature(enable = "avx")]
unsafe fn min_ps_256(a: [f32; 8], b: [f32; 8]) -> [f32; 8] {
    transmute(_mm256_min_ps(transmute(a), transmute(b)))
}

#[no_mangle]
#[target_feature(enable = "avx")]
unsafe fn max_pd_256(a: [f64; 4], b: [f64; 4]) -> [f64; 4] {
    transmute(_mm256_max_pd(transmute(a), transmute(b)))
}

#[no_mangle]
#[target_feature(enable = "avx")]
unsafe fn rcp_ps_256(a: [f32; 8]) -> [f32; 8] {
    transmute(_mm256_rcp_ps(transmute(a)))
}

#[no_mangle]
#[target_feature(enable = "avx")]
unsafe fn cvtps_epi32_256(a: [f32; 8]) -> [i32; 8] {
    transmute(_mm256_cvtps_epi32(transmute(a)))
}

#[no_mangle]
#[target_feature(enable = "avx")]
unsafe fn lddqu_256(p: *const u8) -> [u8; 32] {
    transmute(_mm256_lddqu_si256(p as *const __m256i))
}

#[no_mangle]
#[target_feature(enable = "avx2")]
unsafe fn shuffle_epi8_256(a: [u8; 32], b: [u8; 32]) -> [u8; 32] {
    transmute(_mm256_shuffle_epi8(transmute(a), transmute(b)))
}

#[no_mangle]
#[target_feature(enable = "avx2")]
unsafe fn sad_epu8_256(a: [u8; 32], b: [u8; 32]) -> [u64; 4] {
    transmute(_mm256_sad_epu8(transmute(a), transmute(b)))
}

#[no_mangle]
#[target_feature(enable = "avx2")]
unsafe fn madd_epi16_256(a: [i16; 16], b: [i16; 16]) -> [i32; 8] {
    transmute(_mm256_madd_epi16(transmute(a), transmute(b)))
}

#[no_mangle]
#[target_feature(enable = "avx2")]
unsafe fn maddubs_epi16_256(a: [u8; 32], b: [u8; 32]) -> [i16; 16] {
    transmute(_mm256_maddubs_epi16(transmute(a), transmute(b)))
}

#[no_mangle]
#[target_feature(enable = "avx2")]
unsafe fn mulhrs_epi16_256(a: [i16; 16], b: [i16; 16]) -> [i16; 16] {
    transmute(_mm256_mulhrs_epi16(transmute(a), transmute(b)))
}

#[no_mangle]
#[target_feature(enable = "avx2")]
unsafe fn sll_epi32_256(a: [i32; 8], n: Q2) -> [i32; 8] {
    transmute(_mm256_sll_epi32(transmute(a), transmute(n)))
}

#[no_mangle]
#[target_feature(enable = "avx2")]
unsafe fn sra_epi16_256(a: [i16; 16], n: Q2) -> [i16; 16] {
    transmute(_mm256_sra_epi16(transmute(a), transmute(n)))
}
