

#[no_mangle]
pub fn test(a: bool) -> u32 {
    if a {
        2
    } else {
        3
    }
}