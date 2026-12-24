#![feature(portable_simd, core_intrinsics, repr_simd)]
#![allow(internal_features)]

// `simd_*` intrinsics that the `simd` case does not reach: fma, sqrt, the
// direct insert/extract forms, masked stores, pointer vectors and float casts.

use std::intrinsics::simd;
use std::simd::num::{SimdFloat, SimdInt, SimdUint};
use std::simd::ptr::{SimdConstPtr, SimdMutPtr};
use std::simd::{f32x4, f32x8, f64x2, f64x4, i32x4, i64x2, i8x16, u16x8, u32x4, Mask, StdFloat};

// ---- fma / sqrt ----

#[no_mangle]
fn fma_f32x4(a: [f32; 4], b: [f32; 4], c: [f32; 4]) -> [f32; 4] {
    f32x4::from_array(a).mul_add(f32x4::from_array(b), f32x4::from_array(c)).to_array()
}

#[no_mangle]
fn fma_f64x2(a: [f64; 2], b: [f64; 2], c: [f64; 2]) -> [f64; 2] {
    f64x2::from_array(a).mul_add(f64x2::from_array(b), f64x2::from_array(c)).to_array()
}

#[no_mangle]
fn fma_f32x8(a: [f32; 8], b: [f32; 8], c: [f32; 8]) -> [f32; 8] {
    f32x8::from_array(a).mul_add(f32x8::from_array(b), f32x8::from_array(c)).to_array()
}

#[no_mangle]
fn sqrt_f32x4(a: [f32; 4]) -> [f32; 4] {
    f32x4::from_array(a).sqrt().to_array()
}

#[no_mangle]
fn sqrt_f64x4(a: [f64; 4]) -> [f64; 4] {
    f64x4::from_array(a).sqrt().to_array()
}

#[no_mangle]
fn abs_f64x2(a: [f64; 2]) -> [f64; 2] {
    f64x2::from_array(a).abs().to_array()
}

#[no_mangle]
fn copysign_f32x4(a: [f32; 4], b: [f32; 4]) -> [f32; 4] {
    f32x4::from_array(a).copysign(f32x4::from_array(b)).to_array()
}

#[no_mangle]
fn min_f64x2(a: [f64; 2], b: [f64; 2]) -> [f64; 2] {
    f64x2::from_array(a).simd_min(f64x2::from_array(b)).to_array()
}

#[no_mangle]
fn max_f64x2(a: [f64; 2], b: [f64; 2]) -> [f64; 2] {
    f64x2::from_array(a).simd_max(f64x2::from_array(b)).to_array()
}

#[no_mangle]
fn neg_f64x2(a: [f64; 2]) -> [f64; 2] {
    (-f64x2::from_array(a)).to_array()
}

#[no_mangle]
fn neg_i8x16(a: [i8; 16]) -> [i8; 16] {
    (-i8x16::from_array(a)).to_array()
}

// ---- float reductions ----

#[no_mangle]
fn reduce_product_f32x4(a: [f32; 4]) -> f32 {
    f32x4::from_array(a).reduce_product()
}

#[no_mangle]
fn reduce_sum_f64x4(a: [f64; 4]) -> f64 {
    f64x4::from_array(a).reduce_sum()
}

#[no_mangle]
fn reduce_min_f64x2(a: [f64; 2]) -> f64 {
    f64x2::from_array(a).reduce_min()
}

#[no_mangle]
fn reduce_max_i64x2(a: [i64; 2]) -> i64 {
    i64x2::from_array(a).reduce_max()
}

#[no_mangle]
fn reduce_product_i32x4(a: [i32; 4]) -> i32 {
    i32x4::from_array(a).reduce_product()
}

// ---- direct insert / extract ----

#[no_mangle]
fn extract_const_u32x4(a: [u32; 4]) -> u32 {
    unsafe { simd::simd_extract(u32x4::from_array(a), 2) }
}

#[no_mangle]
fn insert_const_u32x4(a: [u32; 4], x: u32) -> [u32; 4] {
    unsafe { simd::simd_insert(u32x4::from_array(a), 3, x) }.to_array()
}

#[no_mangle]
fn extract_dyn_u16x8(a: [u16; 8], i: u32) -> u16 {
    unsafe { simd::simd_extract_dyn(u16x8::from_array(a), i) }
}

#[no_mangle]
fn insert_dyn_u16x8(a: [u16; 8], i: u32, x: u16) -> [u16; 8] {
    unsafe { simd::simd_insert_dyn(u16x8::from_array(a), i, x) }.to_array()
}

#[no_mangle]
fn extract_f64x2(a: [f64; 2], i: u32) -> f64 {
    unsafe { simd::simd_extract_dyn(f64x2::from_array(a), i) }
}

// ---- select_bitmask ----

#[no_mangle]
fn select_bitmask_i32x4(m: u8, a: [i32; 4], b: [i32; 4]) -> [i32; 4] {
    unsafe { simd::simd_select_bitmask(m, i32x4::from_array(a), i32x4::from_array(b)) }.to_array()
}

#[no_mangle]
fn select_bitmask_u16x8(m: u8, a: [u16; 8], b: [u16; 8]) -> [u16; 8] {
    unsafe { simd::simd_select_bitmask(m, u16x8::from_array(a), u16x8::from_array(b)) }.to_array()
}

#[no_mangle]
fn select_f32x4(m: [bool; 4], a: [f32; 4], b: [f32; 4]) -> [f32; 4] {
    use std::simd::Select;
    Mask::<i32, 4>::from_array(m).select(f32x4::from_array(a), f32x4::from_array(b)).to_array()
}

// ---- masked load / store ----

#[no_mangle]
fn masked_load_i32x4(s: &[i32], or: [i32; 4]) -> [i32; 4] {
    i32x4::load_or(s, i32x4::from_array(or)).to_array()
}

#[no_mangle]
fn masked_store_i32x4(s: &mut [i32], v: [i32; 4]) {
    i32x4::from_array(v).store_select(s, Mask::splat(true))
}

#[no_mangle]
fn masked_store_sel_f32x4(s: &mut [f32], v: [f32; 4], m: [bool; 4]) {
    f32x4::from_array(v).store_select(s, Mask::from_array(m))
}

#[no_mangle]
unsafe fn masked_store_ptr_u16x8(p: *mut u16, v: [u16; 8], m: [bool; 8]) {
    u16x8::from_array(v).store_select_ptr(p, Mask::from_array(m))
}

// ---- pointer vectors ----

#[no_mangle]
fn ptr_offset(base: *const u64, offs: [isize; 2]) -> [usize; 2] {
    let p = std::simd::Simd::<*const u64, 2>::splat(base);
    p.wrapping_offset(std::simd::isizex2::from_array(offs)).addr().to_array()
}

#[no_mangle]
fn ptr_add_mut(base: *mut u32, offs: [usize; 4]) -> [usize; 4] {
    let p = std::simd::Simd::<*mut u32, 4>::splat(base);
    p.wrapping_add(std::simd::usizex4::from_array(offs)).addr().to_array()
}

#[no_mangle]
fn ptr_cast(base: *const u64) -> [usize; 2] {
    let p = std::simd::Simd::<*const u64, 2>::splat(base);
    p.cast::<u8>().wrapping_add(std::simd::usizex2::from_array([1, 3])).addr().to_array()
}

#[no_mangle]
fn ptr_expose(base: *const u8) -> [usize; 2] {
    let p = std::simd::Simd::<*const u8, 2>::splat(base);
    p.expose_provenance().to_array()
}

#[no_mangle]
fn ptr_from_exposed(a: [usize; 2]) -> [usize; 2] {
    let p: std::simd::Simd<*const u8, 2> =
        unsafe { simd::simd_with_exposed_provenance(std::simd::usizex2::from_array(a)) };
    p.addr().to_array()
}

// ---- casts ----

#[no_mangle]
fn cast_f64x2_to_f32(a: [f64; 2]) -> [f32; 2] {
    f64x2::from_array(a).cast::<f32>().to_array()
}

#[no_mangle]
fn cast_f64x2_to_i64(a: [f64; 2]) -> [i64; 2] {
    f64x2::from_array(a).cast::<i64>().to_array()
}

#[no_mangle]
fn cast_f32x4_to_u32(a: [f32; 4]) -> [u32; 4] {
    f32x4::from_array(a).cast::<u32>().to_array()
}

#[no_mangle]
fn cast_f32x4_to_u8(a: [f32; 4]) -> [u8; 4] {
    f32x4::from_array(a).cast::<u8>().to_array()
}

#[no_mangle]
fn cast_u32x4_to_f64(a: [u32; 4]) -> [f64; 4] {
    u32x4::from_array(a).cast::<f64>().to_array()
}

#[no_mangle]
fn cast_i64x2_to_f64(a: [i64; 2]) -> [f64; 2] {
    i64x2::from_array(a).cast::<f64>().to_array()
}

#[no_mangle]
fn cast_u16x8_to_i64(a: [u16; 8]) -> [i64; 8] {
    u16x8::from_array(a).cast::<i64>().to_array()
}

#[no_mangle]
fn cast_i8x16_to_u16(a: [i8; 16]) -> [u16; 16] {
    i8x16::from_array(a).cast::<u16>().to_array()
}

// Unchecked float -> int cast (`simd_cast`, not saturating), only in range values.
#[no_mangle]
fn cast_unchecked_f32x4(a: [f32; 4]) -> [i32; 4] {
    unsafe { simd::simd_cast::<f32x4, i32x4>(f32x4::from_array(a)) }.to_array()
}

#[no_mangle]
fn from_bits_f32x4(a: [u32; 4]) -> [f32; 4] {
    f32x4::from_bits(u32x4::from_array(a)).to_array()
}

#[no_mangle]
fn abs_diff_i32x4(a: [i32; 4], b: [i32; 4]) -> [u32; 4] {
    i32x4::from_array(a).abs_diff(i32x4::from_array(b)).to_array()
}

#[no_mangle]
fn signum_i32x4(a: [i32; 4]) -> [i32; 4] {
    i32x4::from_array(a).signum().to_array()
}
